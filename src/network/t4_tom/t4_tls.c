/*
 * Function definition for TLS and DTLS functionalities
 *
 * Copyright (C) 2011-2021 Chelsio Communications.  All rights reserved.
 * Written By Atul Gupta (atul.gupta@chelsio.com)
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the LICENSE file included in this
 * release for licensing terms and conditions.
 */

#include <crypto/aes.h>
#include <net/tls.h>
#include <linux/types.h>
#include <linux/fcntl.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/toedev.h>
#include <linux/module.h>
#include <linux/fdtable.h>
#include <linux/net.h>
#include <linux/file.h>
#include <linux/crypto.h>
#if defined(CONFIG_T4_ZCOPY_SENDMSG) || defined(CONFIG_T4_ZCOPY_SENDMSG_MODULE)
#include <linux/pagemap.h>
#include <linux/mm.h>
#endif

#include <net/offload.h>
#include <net/tcp.h>
#include <net/ip.h>
#if defined(CONFIG_TCPV6_OFFLOAD)
#include <net/transp_v6.h>
#endif
#include <linux/uaccess.h>
#include <asm/ioctls.h>
#include "defs.h"
#include "t4_ddp.h"
#include "tom.h"
#include "cxgb4_ofld.h"
#include "t4_tcb.h"
#include "t4_msg.h"
#include "t4fw_interface.h"
#include "t4_ma_failover.h"
#include "trace.h"
#include "offload.h"
#include "t4_tls.h"
#include "t4_tlskey.h"

extern void t4_set_tcb_tflag(struct sock *sk, unsigned int bit_pos, int val);
extern void __set_tcb_field(struct sock *sk, struct sk_buff *skb, u16 word,
		u64 mask, u64 val, u8 cookie, int no_reply);
extern void send_or_defer(struct sock *sk, struct tcp_sock *tp,
			  struct sk_buff *skb, int through_l2t);

/*
 * Returns true if an sk_buff carries urgent data.
 */
static inline int skb_urgent(struct sk_buff *skb)
{
	return (ULP_SKB_CB(skb)->flags & ULPCB_FLAG_URG) != 0;
}

static void t4_set_tls_tcb_field(struct sock *sk, u16 word, u64 mask, u64 val)
{
	struct sk_buff *skb;
        struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	unsigned int wrlen = roundup(sizeof(struct cpl_set_tcb_field) +
				     sizeof(struct ulptx_idata), 16);
	unsigned int credits_needed = DIV_ROUND_UP(wrlen , 16);

        if (sk->sk_state == TCP_CLOSE || cplios_flag(sk, CPLIOS_ABORT_SHUTDOWN))
	        return;

        skb = alloc_skb(wrlen, GFP_KERNEL);
        BUG_ON(!skb);

        __set_tcb_field(sk, skb, word, mask, val, 0, 1);
        set_queue(skb, (cplios->txq_idx << 1) | CPL_PRIORITY_DATA, sk);
	cplios->wr_credits -= credits_needed;
	cplios->wr_unacked += credits_needed;
	enqueue_wr(sk, skb);
	cxgb4_ofld_send(cplios->egress_dev, skb);
}

#if defined(CONFIG_CHELSIO_IO_SPIN)
/*
 * Return nanosecond "cycle counter".  This is used to time short intervals
 * via simple unsigned integer subtraction.  E.g. (t1 - t0) < interval.
 */
static inline unsigned long long get_ns_cycles(void)
{
	return (unsigned long long)ktime_to_ns(ktime_get());
}
#endif

/* TLS and DTLS common routines */
int tls_tx_key(struct sock *sk)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);

	return (tls_ofld->tx_key_id >= 0);
}

int tls_rx_key(struct sock *sk)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);

	return (tls_ofld->rx_key_id >= 0);
}

static int nos_ivs(struct sock *sk, int size)
{
	return ceil(size, TLS_MFS);
}

static inline unsigned int sgl_len(unsigned int n)
{
        n--;
        return (3 * n) / 2 + (n & 1) + 2;
}


static int data_sgl_len(const struct sk_buff *skb)
{
	unsigned int cnt;

	cnt = skb_shinfo(skb)->nr_frags;
	return (sgl_len(cnt) * 8);
}

static int is_ivs_imm(struct sock *sk, const struct sk_buff *skb)
{
	int ivs_size = nos_ivs(sk, skb->len) * CIPHER_BLOCK_SIZE;
	int hlen = TLS_WR_CPL_LEN + data_sgl_len(skb);

	if ((hlen + KEY_ON_MEM_SZ + ivs_size) <
	    MAX_IMM_OFLD_TX_DATA_WR_LEN) {
		ULP_SKB_CB(skb)->ulp.tls.iv = 1;
		return 1;
	}
	ULP_SKB_CB(skb)->ulp.tls.iv = 0;
	return 0;
}

static int max_ivs_size(struct sock *sk, int size)
{
	return (nos_ivs(sk, size) * CIPHER_BLOCK_SIZE);
}

static int ivs_size(struct sock *sk, const struct sk_buff *skb)
{
	return (is_ivs_imm(sk, skb) ? (nos_ivs(sk, skb->len) * CIPHER_BLOCK_SIZE) :
		0);
}

/* Set TLS Key-Id in TCB */
static void t4_set_tls_keyid(struct sock *sk, unsigned int key_id)
{
	t4_set_tls_tcb_field(sk, W_TCB_RX_TLS_KEY_TAG,
			 V_TCB_RX_TLS_KEY_TAG(M_TCB_RX_TLS_BUF_TAG),
			 V_TCB_RX_TLS_KEY_TAG(key_id));
}

/* Clear the Rx quiesce */
static void t4_set_rx_quiesce(struct sock *sk, int val)
{
	t4_set_tls_tcb_field(sk, W_TCB_T_FLAGS, 1ULL << S_TF_RX_QUIESCE, val << S_TF_RX_QUIESCE);
}

/* clear quiesce for non-ccs packets */
int tls_clr_quiesce(struct sock *sk)
{
       struct tls_ofld_info *tls_ofld;

       lock_sock(sk);
       tls_ofld = TLS_IO_STATE(sk);
	/* cancel handshake work */
       stop_hndsk_work(sk);

	t4_set_rx_quiesce(sk, 0);
	release_sock(sk);

	return 0;
}

/*
 * Calculate the TLS data expansion size
 */
static int tls_expansion_size(struct sock *sk, int data_len,
				int full_pdus_only,
				unsigned short *pdus_per_ulp)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct tls_scmd *scmd = &tls_ofld->scmd0;
	int expn_size = 0, frag_count = 0,
	    last_frag_size = 0, max_frag_size = 0;
	int exp_per_pdu = 0;
	int hdr_len = ((sk->sk_type == SOCK_DGRAM) ?
		       DTLS_HEADER_LENGTH : TLS_HEADER_LENGTH);

	do {
		max_frag_size = TLS_MFS;
		if (G_SCMD_CIPH_MODE(scmd->seqno_numivs) ==
		   SCMD_CIPH_MODE_AES_GCM) {
			frag_count = (data_len / max_frag_size);
			exp_per_pdu = GCM_TAG_SIZE + AEAD_EXPLICIT_DATA_SIZE +
				hdr_len;
			expn_size =  frag_count * exp_per_pdu;
			if (full_pdus_only) {
				*pdus_per_ulp = data_len / (exp_per_pdu +
					max_frag_size);
				if (*pdus_per_ulp > 32)
					*pdus_per_ulp = 32;
				else if(!*pdus_per_ulp)
					*pdus_per_ulp = 1;
				expn_size = (*pdus_per_ulp) * exp_per_pdu;
				break;
			}	
			if ((last_frag_size = data_len % max_frag_size) > 0) {
				frag_count += 1;
				expn_size += exp_per_pdu;
			}
		}
	} while (0);

	return expn_size;
}

/* Copy IVs to WR */
static int tls_copy_ivs(struct sock *sk, struct sk_buff *skb)

{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	u16 number_of_ivs = 0;
	int err = 0;
	unsigned char *ivs;
	unsigned char *iv_loc = NULL;
	struct page *page;

	number_of_ivs = nos_ivs(sk, skb->len);

	if (number_of_ivs > MAX_IVS_PAGE) {
		pr_warn("MAX IVs in PAGE exceeded %d\n", number_of_ivs);
		return -ENOMEM;
	}

	/* generate the  IVs */
	ivs = kmalloc(number_of_ivs * CIPHER_BLOCK_SIZE, GFP_ATOMIC);
	if (!ivs) {
		pr_warn("Failed to allocate iv space\n");
		return -ENOMEM;
	}
	get_random_bytes(ivs, number_of_ivs * CIPHER_BLOCK_SIZE);

	if (skb_ulp_tls_skb_iv(skb)) {
		/* send the IVs as immediate data in the WR */
		iv_loc = (unsigned char *)__skb_push(skb, number_of_ivs *
						     CIPHER_BLOCK_SIZE);
		if (NULL != iv_loc)
			memcpy(iv_loc, ivs, number_of_ivs * CIPHER_BLOCK_SIZE);
		tls_ofld->copied_imm_ivs_size = number_of_ivs *
			CIPHER_BLOCK_SIZE;
	} else {
		/* Send the IVs as sgls */
		/* Already accounted IV DSGL for credits */
		skb_shinfo(skb)->nr_frags--;
		page = alloc_pages(GFP_ATOMIC | __GFP_COMP, 0);
		if (!page) {
			printk(KERN_ERR "%s : Page allocation for IVs failed\n",
			       __func__);
			err = -ENOMEM;
			goto out;
		}
		memcpy(page_address(page), ivs, number_of_ivs *
		       CIPHER_BLOCK_SIZE);
		skb_fill_page_desc(skb, skb_shinfo(skb)->nr_frags, page, 0,
				   number_of_ivs * CIPHER_BLOCK_SIZE);
		tls_ofld->copied_imm_ivs_size = 0;
	}
out:
	kfree(ivs);
	return err;
}

static unsigned int keyid_to_addr(int start_addr, int keyid)
{
	return ((start_addr + (keyid * TLS_KEY_CONTEXT_SZ)) >> 5);
}

/* Copy Key to WR */
static void tls_copy_tx_key(struct sock *sk, struct sk_buff *skb)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct toedev *tdev = cplios->toedev;
	struct tom_data *td = TOM_DATA(tdev);
	struct ulptx_sc_memrd *sc_memrd;
	struct ulptx_idata *sc;
	u32 immdlen;

	if (tls_ofld->key_location == TLS_SFO_WR_CONTEXTLOC_DDR) {
		immdlen = sizeof(*sc) + sizeof(*sc_memrd);
		sc = (struct ulptx_idata *)__skb_push(skb, immdlen);
		if (NULL != sc) {
			sc->cmd_more = htonl(V_ULPTX_CMD(ULP_TX_SC_NOOP));
			sc->len = htonl(0);
			sc_memrd = (struct ulptx_sc_memrd *)(sc + 1);
			sc_memrd->cmd_to_len = htonl(
						V_ULPTX_CMD(ULP_TX_SC_MEMRD) |
						V_ULP_TX_SC_MORE(1) |
						V_ULPTX_LEN16(
				tls_ofld->key_len >> 4));
			sc_memrd->addr = htonl(keyid_to_addr(td->kmap.start,
					       tls_ofld->tx_key_id));
		}
	}
}

/* TLS/DTLS content type  for CPL SFO */
static inline unsigned char tls_content_type(unsigned char content_type)
{
	switch (content_type) {
	case CONTENT_TYPE_CCS:
		return CPL_TX_TLS_SFO_TYPE_CCS;
	case CONTENT_TYPE_ALERT:
		return CPL_TX_TLS_SFO_TYPE_ALERT;
	case CONTENT_TYPE_HANDSHAKE:
		return CPL_TX_TLS_SFO_TYPE_HANDSHAKE;
	case CONTENT_TYPE_HEARTBEAT:
		return CPL_TX_TLS_SFO_TYPE_HEARTBEAT;
	}
	return CPL_TX_TLS_SFO_TYPE_DATA;
}

static void chelsio_rxkey_ivauth(struct tls_keyctx *kctx)
{
	kctx->iv_to_auth = cpu_to_be64(KEYCTX_TX_WR_IV_V(6ULL) |
				  KEYCTX_TX_WR_AAD_V(1ULL) |
				  KEYCTX_TX_WR_AADST_V(5ULL) |
				  KEYCTX_TX_WR_CIPHER_V(14ULL) |
				  KEYCTX_TX_WR_CIPHERST_V(0ULL) |
				  KEYCTX_TX_WR_AUTH_V(14ULL) |
				  KEYCTX_TX_WR_AUTHST_V(16ULL) |
				  KEYCTX_TX_WR_AUTHIN_V(16ULL));
}

int prepare_key_wr(struct cpl_io_state *cplios,
			  struct tls_keyctx *kctx,
			  u32 keylen, u32 optname,
			  int cipher_type)
{
	unsigned char key[KEY_SIZE];
	unsigned char *key_p, *salt;
	unsigned char ghash_h[AEAD_H_SIZE];
	int ck_size, key_ctx_size, kctx_mackey_size, salt_size;
	struct crypto_aes_ctx aes;
	int ret;

	key_ctx_size = sizeof(struct tls_keyctx) +
		       roundup(keylen, 16) + AEAD_H_SIZE;

	/* GCM mode of AES supports 128 and 256 bit encryption, so
	 * prepare key context base on GCM cipher type
	 */
	switch (cipher_type) {
	case TLS_CIPHER_AES_GCM_128: {
		struct tls12_crypto_info_aes_gcm_128 *gcm_ctx_128 =
			(struct tls12_crypto_info_aes_gcm_128 *)
					&cplios->tls_ofld.crypto_info;
		memcpy(key, gcm_ctx_128->key, keylen);

		key_p            = gcm_ctx_128->key;
		salt             = gcm_ctx_128->salt;
		ck_size          = CHCR_KEYCTX_CIPHER_KEY_SIZE_128;
		salt_size        = TLS_CIPHER_AES_GCM_128_SALT_SIZE;
		kctx_mackey_size = CHCR_KEYCTX_MAC_KEY_SIZE_128;
		break;
	}
	case TLS_CIPHER_AES_GCM_256: {
		struct tls12_crypto_info_aes_gcm_256 *gcm_ctx_256 =
			(struct tls12_crypto_info_aes_gcm_256 *)
					&cplios->tls_ofld.crypto_info;
		memcpy(key, gcm_ctx_256->key, keylen);

		key_p            = gcm_ctx_256->key;
		salt             = gcm_ctx_256->salt;
		ck_size          = CHCR_KEYCTX_CIPHER_KEY_SIZE_256;
		salt_size        = TLS_CIPHER_AES_GCM_256_SALT_SIZE;
		kctx_mackey_size = CHCR_KEYCTX_MAC_KEY_SIZE_256;
		break;
	}
	default:
		pr_err("GCM: Invalid key length %d\n", keylen);
		return -EINVAL;
	}

	/* Calculate the H = CIPH(K, 0 repeated 16 times).
	 * It will go in key context
	 */
	ret = aes_expandkey(&aes, key, keylen);
	if (ret)
		return ret;

	memset(ghash_h, 0, AEAD_H_SIZE);
	aes_encrypt(&aes, ghash_h, ghash_h);
	memzero_explicit(&aes, sizeof(aes));
	cplios->tls_ofld.key_len = key_ctx_size;

	/* Copy the Key context */
	if (optname == TLS_RX) {
		int key_ctx;

		key_ctx = ((key_ctx_size >> 4) << 3);
		kctx->ctx_hdr = FILL_KEY_CRX_HDR(ck_size,
						 kctx_mackey_size,
						 0, 0, key_ctx);
		chelsio_rxkey_ivauth(kctx);
	} else {
		kctx->ctx_hdr = FILL_KEY_CTX_HDR(ck_size,
						 kctx_mackey_size,
						 0, 0, key_ctx_size >> 4);
	}

	memcpy(kctx->salt, salt, salt_size);
	memcpy(kctx->key, key_p, keylen);
	memcpy(kctx->key + keylen, ghash_h, AEAD_H_SIZE);
	/* erase key info from driver */
	memset(key_p, 0, keylen);

	return 0;
}


/* TLS Key bitmap processing */
int tls_init_kmap(struct tom_data *td, struct cxgb4_lld_info *lldi)
{
	unsigned int num_key_ctx, bsize;

	num_key_ctx = (lldi->vr->key.size / TLS_KEY_CONTEXT_SZ);
	bsize = BITS_TO_LONGS(num_key_ctx);

	td->kmap.size = num_key_ctx; 
	td->kmap.available = bsize; 
	td->kmap.addr = t4tom_alloc_mem(sizeof(*td->kmap.addr) *
					      bsize);
	if (!td->kmap.addr)
		return -1;

	td->kmap.start = lldi->vr->key.start;
	spin_lock_init(&td->kmap.lock);
	return 0;
}

static int get_new_keyid(struct sock *sk, u32 optname)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct toedev *tdev = cplios->toedev;
	struct tom_data *td = TOM_DATA(tdev);
	struct net_device *dev = cplios->egress_dev;
	struct adapter *adap = netdev2adap(dev);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	int keyid;

	spin_lock_bh(&td->kmap.lock);
	keyid = find_first_zero_bit(td->kmap.addr, td->kmap.size);
	if (keyid < td->kmap.size) {
		 __set_bit(keyid, td->kmap.addr);
		if (optname == TLS_RX)
			tls_ofld->rx_key_id = keyid;
		else
			tls_ofld->tx_key_id = keyid;
		atomic_inc(&adap->tls_stats.tls_key);
	} else {
		keyid = -1;
	}
	spin_unlock_bh(&td->kmap.lock);
	return keyid;
}

void clear_tls_keyid(struct sock *sk)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct toedev *tdev = cplios->toedev;
	struct tom_data *td = TOM_DATA(tdev);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct net_device *dev = cplios->egress_dev;
	struct adapter *adap = netdev2adap(dev);

	if (!td->kmap.addr)
		return;

	spin_lock_bh(&td->kmap.lock);
	if (tls_ofld->rx_key_id >= 0) {
		__clear_bit(tls_ofld->rx_key_id, td->kmap.addr);
		tls_ofld->rx_key_id = -1;
		atomic_dec(&adap->tls_stats.tls_key);
	}
	if (tls_ofld->tx_key_id >= 0) {
		__clear_bit(tls_ofld->tx_key_id, td->kmap.addr);
		tls_ofld->tx_key_id = -1;
		atomic_dec(&adap->tls_stats.tls_key);
	}
	spin_unlock_bh(&td->kmap.lock);
}

/* Send request to get the key-id */
int tls_program_key_id(struct sock *sk, u32 keylen, u32 optname, int cipher_type)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct toedev *tdev = cplios->toedev;
	struct tom_data *td = TOM_DATA(tdev);
	int kwrlen, kctxlen, keyid, len;
	struct sk_buff *skb;
	struct tls_key_req *kwr;
	struct tls_keyctx *kctx;

	kwrlen = ALIGN(sizeof(*kwr), 16);
	kctxlen = ALIGN((keylen + AEAD_H_SIZE) + sizeof(*kctx), 32);
	len = kwrlen + kctxlen;

	if ((keyid = get_new_keyid(sk, optname)) < 0) {
		return -ENOSPC;
	}

	skb = alloc_skb(len, GFP_KERNEL);
	if (!skb)
		return -ENOMEM;

	kwr = (struct tls_key_req *)__skb_put(skb, len);
	memset(kwr, 0, kwrlen);

	kwr->wr_hi =
		cpu_to_be32(V_FW_WR_OP(FW_ULPTX_WR) |
			    F_FW_WR_COMPL |
			    F_FW_WR_ATOMIC);
	kwr->wr_mid =
		cpu_to_be32(V_FW_WR_LEN16(DIV_ROUND_UP(len, 16)) |
		      V_FW_WR_FLOWID(cplios->tid));
	kwr->protocol = 0;
	kwr->mfs =  htons(TLS_MFS);
	kwr->reneg_to_write_rx = optname;

	/* master command */
	kwr->cmd = cpu_to_be32(V_ULPTX_CMD(ULP_TX_MEM_WRITE) |
			 V_T5_ULP_MEMIO_ORDER(1) |
			 V_T5_ULP_MEMIO_IMM(1));
	kwr->dlen = cpu_to_be32(V_ULP_MEMIO_DATA_LEN(kctxlen >> 5));
	kwr->len16 = cpu_to_be32((cplios->tid << 8) |
				 DIV_ROUND_UP(len - sizeof(struct work_request_hdr), 16));
	kwr->kaddr = cpu_to_be32(V_ULP_MEMIO_ADDR(keyid_to_addr(td->kmap.start, keyid)));

	/* sub command */
	kwr->sc_more = cpu_to_be32(V_ULPTX_CMD(ULP_TX_SC_IMM));	
	kwr->sc_len = cpu_to_be32(kctxlen);

	kctx = (struct tls_keyctx *)(kwr + 1);
	memset(kctx, 0, kctxlen);

	prepare_key_wr(cplios, kctx, keylen, optname, cipher_type);
	set_wr_txq(skb, CPL_PRIORITY_DATA, tls_ofld->tx_qid);
	tls_ofld->key_rqst = 0;
	cplios->wr_credits -= DIV_ROUND_UP(len, 16);
	cplios->wr_unacked += DIV_ROUND_UP(len, 16);
	enqueue_wr(sk, skb);
	cxgb4_ofld_send(cplios->egress_dev, skb);

	return 0;
}

/* Program the key info received from SSL to DDR */
int program_key_context(struct sock *sk, int keylen, int optname, int cipher_type)
{
	struct tls_ofld_info *tls_ofld;
	struct cpl_io_state *cplios;
	int rc = 0;

	lock_sock(sk);
	cplios = CPL_IO_STATE(sk);
	tls_ofld = TLS_IO_STATE(sk);

	/* cancel handshake work */
	stop_hndsk_work(sk);

	if (!sk_in_state(sk, TCPF_ESTABLISHED)) {
		rc = -ENOENT;
		goto out;
	}

	tls_ofld->scmd0.seqno_numivs =
		(V_SCMD_SEQ_NO_CTRL(3) |
		 V_SCMD_PROTO_VERSION(0) |
		 V_SCMD_ENC_DEC_CTRL(SCMD_ENCDECCTRL_ENCRYPT) |
		 V_SCMD_CIPH_AUTH_SEQ_CTRL(1) |
		 V_SCMD_CIPH_MODE(2) |
		 V_SCMD_AUTH_MODE(4) |
		 V_SCMD_HMAC_CTRL(0) |
		 V_SCMD_IV_SIZE(4) |
		 V_SCMD_NUM_IVS(1));

	tls_ofld->scmd0.ivgen_hdrlen =
		(V_SCMD_IV_GEN_CTRL(1) |
		 V_SCMD_KEY_CTX_INLINE(0) |
		 V_SCMD_TLS_FRAG_ENABLE(1));

	/* Flush pending data before new Tx key becomes active */
	if (optname == TLS_TX) {
		if (skb_queue_len(&cplios->tx_queue))
			t4_push_frames(sk, 0);
		tls_ofld->tx_seq_no = 0;
	}

	if ((optname == TLS_RX) ||
	    (tls_ofld->key_location == TLS_SFO_WR_CONTEXTLOC_DDR)) {
		rc = tls_program_key_id(sk, keylen, optname, cipher_type);
		if (rc < 0) {
			t4_set_rx_quiesce(sk, 0);
			tls_ofld->tx_key_id = -1;
			tls_ofld->rx_key_id = -1;
			rc = -EINVAL;
			goto out;
		}
	}

	if (optname == TLS_RX) {
		/* Key address is 3 multiple of key-id */
		t4_set_tls_keyid(sk, (unsigned int)(3 * tls_ofld->rx_key_id));
		t4_set_tls_tcb_field(sk, W_TCB_ULP_RAW,
				 V_TCB_ULP_RAW(M_TCB_ULP_RAW),
				 V_TCB_ULP_RAW((V_TF_TLS_KEY_SIZE(1) |
						V_TF_TLS_CONTROL(1) |
						V_TF_TLS_ACTIVE(1) |
						V_TF_TLS_ENABLE(1))));
		t4_set_tls_tcb_field(sk, W_TCB_TLS_SEQ,
				 V_TCB_TLS_SEQ(M_TCB_TLS_SEQ),
				 V_TCB_TLS_SEQ(0));
		t4_set_rx_quiesce(sk, 0);
	} else {
		if ((tls_ofld->key_location ==
		     TLS_SFO_WR_CONTEXTLOC_IMMEDIATE))
			tls_ofld->tx_key_id = 1;
	}
out:
	release_sock(sk);
	return rc;
}


static void send_tls_rxmod(struct sock *sk)
{
	struct sk_buff *skb;
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct cpl_rx_data_ack *req;

	skb = alloc_ctrl_skb(cplios->ctrl_skb_cache, sizeof(*req));
	if (!skb) {
		printk("failed to alloc skb \n");
		return;
	}
	req = (struct cpl_rx_data_ack *)__skb_put(skb, sizeof(*req));
	INIT_TP_WR_MIT_CPL(req, CPL_RX_DATA_ACK, cplios->tid);
	req->credit_dack = htonl(F_RX_MODULATE_RX);
	set_wr_txq(skb, CPL_PRIORITY_ACK, cplios->port_id);
	cxgb4_ofld_send(cplios->egress_dev, skb);

}

/*
 * Generate the dummy ACK for rx modulation if ServerHelloDone is stuck.
 * Decrease reference count of "sk" and "cplios" in case timer restart is
 * not required.
 */
static void handshake_work(struct work_struct *work)
{
	struct tls_ofld_info *tls_ofld =
		container_of(work, struct tls_ofld_info, hsk_work.work);
	struct sock *sk = tls_ofld->sk;
	struct cpl_io_state *cplios;

	lock_sock(sk);
	/* cplios(CPL_IO_STATE(sk)) = sk->sk_prot->ptr, We hold reference on
	 * sk and ptr(cpl_io_state) but not on sk_prot. At timer expiry it may
	 * possible "sk_prot" pointer is already freed. CPL_IO_STATE(sk) macro
	 * should not be used here to get reference of "cplios"
	 * */
	cplios = container_of(tls_ofld, struct cpl_io_state, tls_ofld);
	if (cplios && (!(sk->sk_state == TCP_CLOSE ||
			sk->sk_state == TCP_TIME_WAIT ||
			tls_ofld->work_done != TLS_CLIENT_WQ_CLR))) {
		send_tls_rxmod(sk);
		schedule_delayed_work(&tls_ofld->hsk_work, TLS_SRV_HELLO_RD_TM);
	} else {
		kref_put(&cplios->kref, t4_cplios_release);
		sock_put(sk);
	}

	release_sock(sk);
}

/* Start handshake parse: Required only for Client TLS, HW BUG#30158 */
void start_hndsk_work(struct sock *sk)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);

	/*Increment refcount so that on expiry sk and 
	 * cplios points to valid memory.*/
	sock_hold(sk);
	kref_get(&cplios->kref);
	schedule_delayed_work(&tls_ofld->hsk_work, TLS_SRV_HELLO_BKOFF_TM);
}

void stop_hndsk_work(struct sock *sk)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);

	tls_ofld->work_done = TLS_CLIENT_WQ_CLR;
	/*In case Work removed successfully from Queue. Decrement the refcount
	 *Otherwise work_handler should decrement the refcount*/
	if (cancel_delayed_work(&tls_ofld->hsk_work)) {
		kref_put(&cplios->kref, t4_cplios_release);
		sock_put(sk);
	}
}

/* To be used from the initial connection establishment modules */
int is_tls_sock(struct sock *sk, struct toedev *dev)
{
	unsigned short src_port = 0, dst_port = 0;
	int *usr_tls_ports = NULL;
	int i = 0;

	/* Assuming we are inside server.Get the source port from the sk
	 * and see if it is available in the list of TLS ports
	 * configured by the application
	 */
	if (!sk || !inet_sk(sk))
		return 0;

	src_port = htons(inet_sk(sk)->inet_sport);
	dst_port = htons(inet_sk(sk)->inet_dport);
	usr_tls_ports = TOM_TUNABLE(dev, tls_ports);

	for (; i < MAX_TLS_PORTS; i++) {
		if ((src_port == *(usr_tls_ports + i)) ||
		    (dst_port == *(usr_tls_ports + i))) {
			return 1;
		}
	}
	return 0;
}

int is_tls_offload(struct sock *sk)
{
	if (TLS_IO_STATE(sk) && TLS_IO_STATE(sk)->tls_offload)
		return 1;
	return 0;
}

/* To be used from the common code areas */
int is_tls_offload_skb(struct sock *sk, const struct sk_buff *skb)
{
	if (is_tls_offload(sk) && skb_ulp_tls_skb_flags(skb))
		return 1;
	return 0;
}

void tls_offload_init(void *ctx)
{
	struct cpl_io_state *cplios = (struct cpl_io_state *)ctx;
	struct tls_ofld_info *tls_ofld = &cplios->tls_ofld;

	memset(tls_ofld, 0, sizeof(*tls_ofld));
	cplios->ulp_mode = ULP_MODE_TLS;
	skb_queue_head_init(&tls_ofld->sk_recv_queue);
	tls_ofld->key_location = TLS_SFO_WR_CONTEXTLOC_DDR;
	tls_ofld->sk = cplios->sk;
	INIT_DELAYED_WORK(&tls_ofld->hsk_work, handshake_work);
	tls_ofld->rx_key_id = -1;
	tls_ofld->tx_key_id = -1;
	tls_ofld->tls_offload = 1;
	kref_init(&tls_ofld->kref);
}

/*
 * TLS specific routines
 */
static inline __be64 tls_sequence_number(struct tls_ofld_info *tls_ofld)
{
	return (tls_ofld->tx_seq_no++);
}

struct sk_buff *alloc_tls_tx_skb(struct sock *sk, int size, bool zcopy)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct sk_buff *skb;

	skb = alloc_skb(((zcopy ? 0 : size) + TLS_TX_HEADER_LEN +
			 KEY_ON_MEM_SZ + max_ivs_size(sk, size)),
			sk->sk_allocation);
	if (likely(skb)) {
		skb_reserve(skb, (TLS_TX_HEADER_LEN +
				  KEY_ON_MEM_SZ + max_ivs_size(sk, size)));
		skb_entail(sk, skb, ULPCB_FLAG_NEED_HDR);
		skb_reset_transport_header(skb);
		ULP_SKB_CB(skb)->ulp.tls.type = tls_ofld->sd.type;
		ULP_SKB_CB(skb)->ulp.tls.ofld = 1;
	}

	return skb;
}

/*  Get TLS WR Size */
int tls_wr_size(struct sock *sk, const struct sk_buff *skb, bool size)
{
	int wr_size;

	wr_size = TLS_WR_CPL_LEN; 
	wr_size += KEY_ON_MEM_SZ;
	wr_size += ivs_size(sk, skb);

	if (size)
		return wr_size;

	/* frags counted for IV dsgl */
	if (!skb_ulp_tls_skb_iv(skb))
		skb_shinfo(skb)->nr_frags++;

	return wr_size;
}

/* Create TLS TX Data WR */
static inline void tls_tx_data_wr(struct sock *sk, struct sk_buff *skb,
				  int dlen, int tls_immd, u32 credits,
				  int expn, int pdus)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	unsigned char *req = NULL;
	struct fw_tlstx_data_wr *req_wr = NULL;
	struct cpl_tx_tls_sfo *req_cpl = NULL;
	unsigned char data_type = 0;
	struct tls_scmd *scmd = &tls_ofld->scmd0;
	struct tls_scmd *updated_scmd;
	unsigned int wr_ulp_mode_force;
	int immd_len;
	int len = dlen + expn;
	int iv_imm = skb_ulp_tls_skb_iv(skb);
	struct net_device *dev = cplios->egress_dev;
	struct adapter *adap = netdev2adap(dev);

	atomic_inc(&adap->tls_stats.tls_pdu_tx);

	dlen = (dlen < TLS_MFS) ? dlen :
		TLS_MFS;

	updated_scmd = scmd;
	updated_scmd->seqno_numivs &= 0xffffff80;
	updated_scmd->seqno_numivs |= V_SCMD_NUM_IVS(pdus);
	tls_ofld->scmd0 = *updated_scmd;

	req = (unsigned char *)__skb_push(skb, sizeof(struct cpl_tx_tls_sfo));
	req_cpl = (struct cpl_tx_tls_sfo *)req;
	req = (unsigned char *)__skb_push(skb, (sizeof(struct
						       fw_tlstx_data_wr)));
	req_wr = (struct fw_tlstx_data_wr *)req;

	immd_len = (tls_immd ? dlen : 0);
	req_wr->op_to_immdlen =
		htonl(V_FW_WR_OP(FW_TLSTX_DATA_WR) |
		      V_FW_TLSTX_DATA_WR_COMPL(1) |
		      V_FW_TLSTX_DATA_WR_IMMDLEN(immd_len));
	req_wr->flowid_len16 = htonl(V_FW_TLSTX_DATA_WR_FLOWID(cplios->tid) |
				     V_FW_TLSTX_DATA_WR_LEN16(credits));
	wr_ulp_mode_force = V_TX_ULP_MODE(ULP_MODE_TLS);

	if (is_ofld_sg_reqd(skb))
		wr_ulp_mode_force |= F_FW_OFLD_TX_DATA_WR_ALIGNPLD |
			((tcp_sk(sk)->nonagle & TCP_NAGLE_OFF) ? 0 :
			 F_FW_OFLD_TX_DATA_WR_ALIGNPLDSHOVE);

	req_wr->lsodisable_to_flags = htonl(V_TX_ULP_MODE(ULP_MODE_TLS) |
					    V_TX_URG(skb_urgent(skb)) |
					    F_T6_TX_FORCE |
					    wr_ulp_mode_force |
					    V_TX_SHOVE((!cplios_flag(sk,
						CPLIOS_TX_MORE_DATA)) &&
						       skb_queue_empty(
							&cplios->tx_queue)));

	req_wr->ctxloc_to_exp = htonl(V_FW_TLSTX_DATA_WR_NUMIVS(pdus) |
				      V_FW_TLSTX_DATA_WR_EXP(expn) |
				      V_FW_TLSTX_DATA_WR_CTXLOC(
						tls_ofld->key_location) |
				      V_FW_TLSTX_DATA_WR_IVDSGL(!iv_imm) |
				      V_FW_TLSTX_DATA_WR_KEYSIZE(
					tls_ofld->key_len >>
					4));

	/* Fill in the length */
	req_wr->plen = htonl(len);
	req_wr->mfs = htons(TLS_MFS);
	req_wr->adjustedplen_pkd =
		htons(V_FW_TLSTX_DATA_WR_ADJUSTEDPLEN(tls_ofld->adjusted_plen));
	req_wr->expinplenmax_pkd =
		htons(V_FW_TLSTX_DATA_WR_EXPINPLENMAX(tls_ofld->expn_per_ulp));
	req_wr->pdusinplenmax_pkd =
		V_FW_TLSTX_DATA_WR_PDUSINPLENMAX(tls_ofld->pdus_per_ulp);
	req_wr->r10 = 0;

	data_type = tls_content_type(ULP_SKB_CB(skb)->ulp.tls.type);
	req_cpl->op_to_seg_len = htonl(V_CPL_TX_TLS_SFO_OPCODE(CPL_TX_TLS_SFO) |
				       V_CPL_TX_TLS_SFO_DATA_TYPE(data_type) |
				       V_CPL_TX_TLS_SFO_CPL_LEN(2) |
				       V_CPL_TX_TLS_SFO_SEG_LEN(dlen));
	req_cpl->pld_len = htonl(len - expn);

	req_cpl->type_protover = htonl(V_CPL_TX_TLS_SFO_TYPE(
				(data_type == CPL_TX_TLS_SFO_TYPE_HEARTBEAT) ?
				CONTENT_TYPE_HEARTBEAT : 0)|
			        V_CPL_TX_TLS_SFO_PROTOVER(0));

	/* create the s-command */
	req_cpl->r1_lo = 0;
	req_cpl->seqno_numivs  = htonl(tls_ofld->scmd0.seqno_numivs);
	req_cpl->ivgen_hdrlen = htonl(tls_ofld->scmd0.ivgen_hdrlen);
	req_cpl->scmd1 = cpu_to_be64(tls_sequence_number(tls_ofld));
}

/* WR with IV, KEY and CPL SFO added */
void make_tlstx_data_wr(struct sock *sk, struct sk_buff *skb,
			int tls_imm, int tls_len, u32 credits)
{
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	int expn_sz = 0;
	int pdus = ceil(tls_len, TLS_MFS);
	unsigned short pdus_per_ulp = 0;

	expn_sz = tls_expansion_size(sk, tls_len, 0, NULL);
	if(!tls_ofld->computation_done) {
		tls_ofld->expn_per_ulp = tls_expansion_size(sk,
				tls_ofld->fcplenmax, 1, &pdus_per_ulp);
		tls_ofld->pdus_per_ulp = pdus_per_ulp;
		tls_ofld->adjusted_plen = tls_ofld->pdus_per_ulp *
			((tls_ofld->expn_per_ulp/tls_ofld->pdus_per_ulp) +
			 TLS_MFS);
		tls_ofld->computation_done = 1;
	}
	tls_copy_ivs(sk, skb);
	tls_copy_tx_key(sk, skb);
	tls_tx_data_wr(sk, skb, tls_len, tls_imm, credits, expn_sz, pdus);
	tls_ofld->tx_seq_no += (pdus - 1);
}

/* Read TLS header to find content type and data length */
int tls_header_read(struct tls_hdr *thdr, struct iov_iter *from)
{
	if (copy_from_iter(thdr, sizeof(*thdr), from) != sizeof(*thdr))
		return -EFAULT;
	return htons(thdr->length);
}

/* TLS receive routine to process TLS CMP/Data skb and copy to user buffer */
int chelsio_tlsv4_recvmsg(struct sock *sk,
			  struct msghdr *msg, size_t len,
			  int nonblock, int flags, int *addr_len)
{
	struct cpl_io_state *cplios = CPL_IO_STATE(sk);
	struct tls_ofld_info *tls_ofld = TLS_IO_STATE(sk);
	struct tcp_sock *tp = tcp_sk(sk);
	int copied = 0, buffers_freed = 0;
	int target;             /* Read at least this many bytes */
	long timeo;
	unsigned long avail;    /* amount of available data in current skb */
	struct net_device *dev = cplios->egress_dev;
	struct adapter *adap = netdev2adap(dev);

#if defined(CONFIG_CHELSIO_IO_SPIN)
	/*
	 * Initialize I/O spin state variables.  (We need to initialize
	 * spin_ns; the others are to avoid annoying compiler warnings.)
	 */
	unsigned int spin_us = 0;
	unsigned long long spin_ns = 0;
	unsigned long long spin_start = 0;
#endif
	timeo = sock_rcvtimeo(sk, nonblock);
	target = sock_rcvlowat(sk, flags & MSG_WAITALL, len);

	/*
	 * Check to see if we need to grow receive window.
	 */
	if (unlikely(cplios_flag(sk, CPLIOS_UPDATE_RCV_WND)))
		t4_cleanup_rbuf(sk, copied);

#if defined(CONFIG_CHELSIO_IO_SPIN)
	/*
	 * If the administrator has selected to have us spin for recvmsg()
	 * I/O, setup our I/O spin state variables.  Rather than immediately
	 * going to sleep waiting for ingress data when none is available, we
	 * keep spinning for the specified time interval (specified in
	 * microseconds) before giving up and sleeping waiting for new ingress
	 * data.  For latency-sensitive applications this can be a big win
	 * (even though it does waste CPU).
	 *
	 * Note that we can actually be called with the socket in closing
	 * state and with our offload resources released (including our TOE
	 * Device).  So we need to be paranoid here.
	 */
	if (cplios->toedev != NULL) {
		spin_us = TOM_TUNABLE(cplios->toedev, recvmsg_spin_us);
		if (spin_us) {
			spin_ns = (unsigned long long)spin_us * 1000;
			spin_start = get_ns_cycles();
		}
	}
#endif

	do {
		struct sk_buff *skb;
		u32 offset = 0;

		if (unlikely(tp->urg_data && tp->urg_seq == tp->copied_seq)) {
			if (copied)
				break;
			if (signal_pending(current)) {
				copied = timeo ? sock_intr_errno(timeo) :
					-EAGAIN;
				break;
			}
		}

		skb = skb_peek(&sk->sk_receive_queue);
		if (skb)
			goto found_ok_skb;
		/*
		 * The receive queue is empty and here we are asking for more
		 * data.  Before we do anything else, check to see if we have
		 * data queued up to send and if there's available write
		 * space.  If so, push it along and free up the write space.
		 * This is a major win for request-response style
		 * communication patterns and doesn't hurt bulk data
		 * applications.
		 */
		if (cplios->wr_credits &&
		    skb_queue_len(&cplios->tx_queue) &&
		    t4_push_frames(sk, cplios->wr_credits ==
				   cplios->wr_max_credits))
			sk->sk_write_space(sk);

		if (copied >= target && !sk->sk_backlog.tail)
			break;

		if (copied) {
			if (sk->sk_err || sk->sk_state == TCP_CLOSE ||
			    sk_no_receive(sk) ||
			    signal_pending(current))
				break;

			if (!timeo)
				break;

		} else {
			if (sock_flag(sk, SOCK_DONE))
				break;
			if (sk->sk_err) {
				copied = sock_error(sk);
				break;
			}
			if (sk_no_receive(sk))
				break;
			if (sk->sk_state == TCP_CLOSE) {
				copied = -ENOTCONN; /* SOCK_DONE is off here */
				break;
			}
			if (!timeo) {
				copied = -EAGAIN;
				break;
			}
			if (signal_pending(current)) {
				copied = sock_intr_errno(timeo);
				break;
			}
		}

		if (sk->sk_backlog.tail) {
			/* Do not sleep, just process backlog. */
			release_sock(sk);
			lock_sock(sk);
			t4_cleanup_rbuf(sk, copied);
			continue;
		}

		if (copied >= target) {
			break;
		} else {
			t4_cleanup_rbuf(sk, copied);
#if defined(CONFIG_CHELSIO_IO_SPIN)
			/*
			 * If we're configured for spinning a bit before
			 * giving up and going to sleep to wait for ingress
			 * data, just retry to see if any data has arrived ...
			 */
			if (spin_ns &&
			    get_ns_cycles() - spin_start < spin_ns) {
				release_sock(sk);
				lock_sock(sk);
				continue;
			}
#endif
			sk_wait_data(sk, &timeo);
#if defined(CONFIG_CHELSIO_IO_SPIN)
			/*
			 * If we're configured to spin a bit and the caller
			 * has indicated that it wants to get all of the
			 * requested data length, then set up our I/O spin
			 * state to spin again.  Otherwise, turn off I/O
			 * spinning because the only reason we're back is
			 * because there's more data or we timed out.  (Mostly
			 * this just saves the call to get_ns_cycles().)
			 */
			if (spin_ns) {
				if (flags & MSG_WAITALL)
					spin_start = get_ns_cycles();
				else
					spin_ns = 0;
			}
#endif
		}
		continue;

found_ok_skb:
		if (!skb->len) {                /* ubuf dma is complete */
			tom_eat_ddp_skb(sk, skb);

			if (!copied && !timeo) {
				copied = -EAGAIN;
				break;
			}

			if (copied < target) {
				release_sock(sk);
				lock_sock(sk);
				continue;
			}

			break;
		}

		offset = tls_ofld->copied_seq;
		avail = skb->len - offset;
		if (len < avail)
			avail = len;

		/*
		 * Check if the data we are preparing to copy contains urgent
		 * data.  Either stop short of urgent data or skip it if it's
		 * first and we are not delivering urgent data inline.
		 */
		if (unlikely(tp->urg_data)) {
			u32 urg_offset = tp->urg_seq - tp->copied_seq;

			if (urg_offset < avail) {
				if (urg_offset) {
					/* stop short of the urgent data */
					avail = urg_offset;
				} else if (!sock_flag(sk, SOCK_URGINLINE)) {
					/* First byte is urgent, skip */
					tp->copied_seq++;
					offset++;
					avail--;
					if (!avail)
						goto skip_copy;
				}
			}
		}
		 /* Set record type if not already done. For a non-data record,
		 * do not proceed if record type could not be copied.
		 */
		if (ULP_SKB_CB(skb)->flags & ULPCB_FLAG_TLS_HDR) {
			struct tls_hdr *thdr = (struct tls_hdr *)skb->data;
			int cerr = 0;

			cerr = put_cmsg(msg, SOL_TLS, TLS_GET_RECORD_TYPE,
					sizeof(thdr->type), &thdr->type);

			if (cerr && thdr->type != CONTENT_TYPE_APP_DATA)
				return -EIO;
			/*  don't send tls header, skip copy */
			goto skip_copy;
		}

		if (skb_copy_datagram_msg(skb, offset, msg, avail)) {
			if (!copied) {
				copied = -EFAULT;
				break;
			}
		}

		copied += avail;
		len -= avail;
		tls_ofld->copied_seq += avail;

skip_copy:
		if (tp->urg_data && after(tp->copied_seq, tp->urg_seq))
			tp->urg_data = 0;

		/*
		 * If the buffer is fully consumed free it.
		 * Handle any events it indicates.
		 */
		if((avail + offset >= skb->len)) {
			struct sk_buff *next_skb;

			if (ULP_SKB_CB(skb)->flags & ULPCB_FLAG_TLS_HDR) {
				tp->copied_seq += skb->len;
				tls_ofld->recv_pld_len = skb->hdr_len;
			} else {
				atomic_inc(&adap->tls_stats.tls_pdu_rx);
				tp->copied_seq += tls_ofld->recv_pld_len;
			}
			tom_eat_skb(sk, skb);
			buffers_freed++;
			tls_ofld->copied_seq = 0;
			next_skb = skb_peek(&sk->sk_receive_queue);
			if  (copied >= target &&
			     !next_skb)
				break;
			if (ULP_SKB_CB(next_skb)->flags & ULPCB_FLAG_TLS_HDR)
                                break;
		}
	} while (len > 0);

	/*
	 * If we can still receive decide what to do in preparation for the
	 * next receive.  Note that RCV_SHUTDOWN is set if the connection
	 * transitioned to CLOSE but not if it was in that state to begin with.
	 */
	if (likely(!sk_no_receive(sk))) {
		/*
		 * If we have DDP pending, turn off DDP and pull in any
		 * completed DDP skbs on the receive queue.
		 */
	}

	/* Recheck SHUTDOWN conditions as t4_cancel_ubuf
	 * can release sock lock
	 */
	if (buffers_freed)
		t4_cleanup_rbuf(sk, copied);
	release_sock(sk);
	return copied;
}
