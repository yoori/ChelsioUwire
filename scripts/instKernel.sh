#! /bin/bash

PWD=$(pwd)
srcDir=${PWD}/kernels
paholeDir=${PWD}/kernels/pahole
pkver="6.6.28"
UNAME_R=$(uname -r)
ARCH=$(uname -m)
kernelDir=${srcDir}/kernel-${pkver}/
tgtkdir=/usr/src/linux-${pkver}-chelsio
kernel_reboot=0
supportedDist="RHEL7.3 RHEL7.4 RHEL7.5 RHEL7.6 RHEL7.7 RHEL7.8 RHEL7.9 RHEL8.0 RHEL8.1 RHEL8.2 RHEL8.3 RHEL8.4 RHEL8.5 RHEL8.6 RHEL8.7 RHEL8.8 RHEL8.9 RHEL9.0 RHEL9.1 RHEL9.2 RHEL9.3 SLES15sp4"
kdist=$1
ssl=0

GREEN='\033[0;32m'
WARNING='\033[93m'
FAIL='\033[91m'
RESET='\033[0m'

cpu_count=$(getconf _NPROCESSORS_ONLN)

#CRYPTOKPARAMS=("CONFIG_XFRM_USER=y CONFIG_NET_KEY=y CONFIG_INET=y CONFIG_IP_ADVANCED_ROUTER=y CONFIG_IP_MULTIPLE_TABLES=y CONFIG_INET_AH=y CONFIG_INET_ESP=y CONFIG_INET_IPCOMP=y CONFIG_INET_XFRM_MODE_TRANSPORT=y CONFIG_INET_XFRM_MODE_TUNNEL=y CONFIG_INET_XFRM_MODE_BEET=y CONFIG_IPV6=y CONFIG_INET6_AH=y CONFIG_INET6_ESP=y CONFIG_INET6_IPCOMP=y CONFIG_INET6_XFRM_MODE_TRANSPORT=y CONFIG_INET6_XFRM_MODE_TUNNEL=y CONFIG_INET6_XFRM_MODE_BEET=y CONFIG_IPV6_MULTIPLE_TABLES=y CONFIG_NETFILTER=y CONFIG_NETFILTER_XTABLES=y CONFIG_NETFILTER_XT_MATCH_POLICY=y")
#CRYPTOKPARAMS=("CONFIG_CRYPTO_USER_API_AEAD=y CONFIG_XFRM_USER=y CONFIG_NET_KEY=y CONFIG_INET=y CONFIG_IP_ADVANCED_ROUTER=y CONFIG_IP_MULTIPLE_TABLES=y CONFIG_INET_AH=y CONFIG_INET_ESP=y CONFIG_INET_IPCOMP=y CONFIG_INET_XFRM_MODE_TRANSPORT=y CONFIG_INET_XFRM_MODE_TUNNEL=y CONFIG_INET_XFRM_MODE_BEET=y CONFIG_IPV6=y CONFIG_INET6_AH=y CONFIG_INET6_ESP=y CONFIG_INET6_IPCOMP=y CONFIG_INET6_XFRM_MODE_TRANSPORT=y CONFIG_INET6_XFRM_MODE_TUNNEL=y CONFIG_INET6_XFRM_MODE_BEET=y CONFIG_IPV6_MULTIPLE_TABLES=y CONFIG_NETFILTER=y CONFIG_NETFILTER_XTABLES=y CONFIG_NETFILTER_XT_MATCH_POLICY=y CONFIG_CRYPTO_USER_API_HASH=y CONFIG_CRYPTO_USER_API_SKCIPHER=y CONFIG_CRYPTO_USER_API_RNG=y")

CRYPTOKPARAMS=("CONFIG_TLS=m CONFIG_KEYS=y CONFIG_KEYS_DEBUG_PROC_KEYS=y CONFIG_SECURITY=y CONFIG_SECURITY_NETWORK=y CONFIG_SECURITY_NETWORK_XFRM=y CONFIG_LSM_MMAP_MIN_ADDR=65536 CONFIG_SECURITY_SELINUX=y CONFIG_SECURITY_SELINUX_BOOTPARAM=y CONFIG_SECURITY_SELINUX_BOOTPARAM_VALUE=1 CONFIG_SECURITY_SELINUX_DISABLE=y CONFIG_SECURITY_SELINUX_DEVELOP=y CONFIG_SECURITY_SELINUX_AVC_STATS=y CONFIG_SECURITY_SELINUX_CHECKREQPROT_VALUE=1 CONFIG_DEFAULT_SECURITY_SELINUX=y CONFIG_DEFAULT_SECURITY="selinux" CONFIG_CRYPTO=y CONFIG_CRYPTO_FIPS=y CONFIG_CRYPTO_ALGAPI=y CONFIG_CRYPTO_ALGAPI2=y CONFIG_CRYPTO_AEAD=y CONFIG_CRYPTO_AEAD2=y CONFIG_CRYPTO_BLKCIPHER=y CONFIG_CRYPTO_BLKCIPHER2=y CONFIG_CRYPTO_HASH=y CONFIG_CRYPTO_HASH2=y CONFIG_CRYPTO_RNG=y CONFIG_CRYPTO_RNG2=y CONFIG_CRYPTO_PCOMP=y CONFIG_CRYPTO_PCOMP2=y CONFIG_CRYPTO_MANAGER=y CONFIG_CRYPTO_MANAGER2=y CONFIG_CRYPTO_NULL=y CONFIG_CRYPTO_WORKQUEUE=y CONFIG_CRYPTO_TEST=m CONFIG_CRYPTO_GCM=y CONFIG_CRYPTO_SEQIV=y CONFIG_CRYPTO_CBC=y CONFIG_CRYPTO_CTR=y CONFIG_CRYPTO_ECB=y CONFIG_CRYPTO_HMAC=y CONFIG_CRYPTO_GHASH=y CONFIG_CRYPTO_MD4=m CONFIG_CRYPTO_MD5=y CONFIG_CRYPTO_SHA1=y CONFIG_CRYPTO_SHA256=y CONFIG_CRYPTO_AES=y CONFIG_CRYPTO_AES_X86_64=y CONFIG_CRYPTO_ZLIB=y CONFIG_CRYPTO_LZO=y CONFIG_CRYPTO_USER_API=y CONFIG_CRYPTO_USER_API_HASH=y CONFIG_CRYPTO_USER_API_SKCIPHER=y CONFIG_CRYPTO_HW=y CONFIG_CRYPTO_USER_API_AEAD=m CONFIG_CRYPTO_CRYPTD=y CONFIG_CRYPTO_MCRYPTD=y CONFIG_CRYPTO_AUTHENC=y CONFIG_CRYPTO_CCM=y CONFIG_CRYPTO_CTS=y CONFIG_CRYPTO_XTS=y CONFIG_CRYPTO_SHA512=y CONFIG_CRYPTO_DEFLATE=y CONFIG_CRYPTO_ANSI_CPRNG=y CONFIG_CRYPTO_USER_API_RNG=y")
ISERKPARAMS=("CONFIG_INFINIBAND_ISER=m CONFIG_INFINIBAND_ISERT=m")
NVMKPARAMS=("CONFIG_NVME_CORE=m CONFIG_NVME_FABRICS=m CONFIG_NVME_TCP=m CONFIG_NVME_TARGET_TCP=m CONFIG_BLK_DEV_NVME=m CONFIG_NVME_RDMA=m CONFIG_NVME_TARGET=m CONFIG_NVME_TARGET_RDMA=m CONFIG_NVME_RDMA=m CONFIG_BLK_DEV_NULL_BLK=m CONFIG_CONFIGFS_FS=y")
LIOKPARAMS=("CONFIG_TARGET_CORE=m CONFIG_ISCSI_TARGET=m CONFIG_CONFIGFS_FS=m CONFIG_CRYPTO_CRC32C_INTEL=m CONFIG_CRYPTO_CRCT10DIF=m CONFIG_CRC_T10DIF=m")
ARMPARAMS=("CONFIG_CHELSIO_T1=m CONFIG_CHELSIO_T1_1G=y CONFIG_CHELSIO_T3=m CONFIG_CHELSIO_T4=m CONFIG_CHELSIO_T4VF=m CONFIG_INFINIBAND_USER_MAD=m CONFIG_INFINIBAND_USER_ACCESS=m CONFIG_INFINIBAND_USER_MEM=y CONFIG_INFINIBAND_CXGB3=m CONFIG_INFINIBAND_CXGB3_DEBUG=y CONFIG_INFINIBAND_CXGB4=m CONFIG_SCSI_CXGB3_ISCSI=m CONFIG_SCSI_CXGB4_ISCSI=m")
OVSPARAMS=("CONFIG_CMA=y CONFIG_NF_TABLES=m CONFIG_NF_TABLES_INET=m CONFIG_NET_UDP_TUNNEL=m CONFIG_NF_NAT=m CONFIG_NF_NAT_IPV4=m CONFIG_NF_NAT_IPV6=m CONFIG_NF_NAT_PROTO_GRE=m CONFIG_NF_CONNTRACK=m CONFIG_NF_DEFRAG_IPV6=m CONFIG_LIBCRC32C=m CONFIG_NF_DEFRAG_IPV4=m CONFIG_OPENVSWITCH=m CONFIG_OPENVSWITCH_GRE=m CONFIG_OPENVSWITCH_VXLAN=m CONFIG_OPENVSWITCH_GENEVE=m CONFIG_IPV6_GRE=m CONFIG_NET_IPGRE=m CONFIG_NF_CT_PROTO_GRE=m")


distro=${kdist}
for distn in $supportedDist ; do
        if [[ "$distn" =~ "$distro" ]] ; then
                ssl=1
                break
        else
                ssl=0
        fi
done


function print_title
{
	echo
	echo "*******************************************************"
	echo "     Installing $1"
	echo "*******************************************************"
	echo
}


function checkkernel
{
        #check if kernel has crypto params enabled or kernel installed by chelsio
        echo "Checking for Kernel Version"
        ktag=$(echo ${UNAME_R} | cut -d . -f3 | cut -d - -f2)
        if [[ $ktag == "chelsio" ]] ; then
                installkernel=0
		echo "The Current kernel has all settings configured"
		exit 0
        fi
}

function progress
{
	p=0
	pid=$1
	spin='-\|/'
	while kill -0 $pid 2>/dev/null ; do
		p=$(( (p+1) %4 ))
		echo -en "\b${spin:$p:1}"
		sleep .1
	done
	echo -ne "\b${GREEN}Done${RESET}\n"
}

function prepKconfig
{
	echo "Preparing kernel config file"
	cd $tgtkdir;
	bootconfig=`ls /boot/config-$UNAME_R | head -1 `
	[[ ! -f $bootconfig ]] && bootconfig=`ls -t /boot/config* | head -1 `
	cp $bootconfig .config
	kfconfig=".config"
	sed -i 's/# CONFIG_RDMA_SIW is not set/CONFIG_RDMA_SIW=m/g' $kfconfig
	if [[ $ssl -eq 1 ]] ; then
		for cpr in ${CRYPTOKPARAMS[*]} ; do
			cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
			[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
		done
	
		sed -i 's/CONFIG_CRYPTO_CRYPTD=m/CONFIG_CRYPTO_CRYPTD=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_MCRYPTD=m/CONFIG_CRYPTO_MCRYPTD=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_AUTHENC=m/CONFIG_CRYPTO_AUTHENC=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_CCM=m/CONFIG_CRYPTO_CCM=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_CTS=m/CONFIG_CRYPTO_CTS=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_XTS=m/CONFIG_CRYPTO_XTS=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_SHA512=m/CONFIG_CRYPTO_SHA512=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_DEFLATE=m/CONFIG_CRYPTO_DEFLATE=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_ANSI_CPRNG=m/CONFIG_CRYPTO_ANSI_CPRNG=y/g' $kfconfig
		sed -i 's/CONFIG_CRYPTO_USER_API_RNG=m/CONFIG_CRYPTO_USER_API_RNG=y/g' $kfconfig
		sed -i 's/CONFIG_SYSTEM_TRUSTED_KEYS="certs\/rhel.pem"/CONFIG_SYSTEM_TRUSTED_KEYS=""/g' $kfconfig

	fi
	for cpr in ${ISERKPARAMS[*]} ; do
		cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
		[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
	done
	for cpr in ${NVMKPARAMS[*]} ; do
		cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
		[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
	done
	for cpr in ${LIOKPARAMS[*]} ; do
		cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
		[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
	done
	for cpr in ${OVSPARAMS[*]} ; do
		cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
		[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
	done
	if [[ $(echo ${ARCH} | grep -c aarch64 ) -gt 0 ]] ; then
		for cpr in ${ARMPARAMS[*]} ; do
			cpLT=$(echo $cpr | awk -F '=' '{print $1}' )
			[[ $(zgrep "${cpLT}=[y|m]" $kfconfig) ]] || echo $cpr >> $kfconfig
		done
	fi
	
}

function install_pahole
{
	( cd ${paholeDir} ; rm -rf ${paholeDir}/build ;  mkdir ${paholeDir}/build ; cd ${paholeDir}/build ; echo -n "Building/Installing pahole..." ; cmake -D__LIB=lib .. && make install)  ;
        echo /usr/local/lib > /etc/ld.so.conf.d/pahole.conf
        ldconfig

}

function install_kernel
{
	print_title "Kernel-$pkver with Crypto support"
	echo -n "Copying Kernel source to $tgtkdir :   " ; 
	( mkdir -p $tgtkdir ; cp -rf $kernelDir/* $tgtkdir/ ; cp -rf $kernelDir/.* $tgtkdir/ 2>/dev/null ) &
	pid=$! # Process Id of the previous running command
	progress $pid
	( cd ${tgtkdir} && make clean > /dev/null 2>&1 ) ;
	cd ${tgtkdir} ;
	prepKconfig
	make olddefconfig
	sed -i 's/# CONFIG_RDMA_SIW is not set/CONFIG_RDMA_SIW=m/g' $kfconfig
	make -j ${cpu_count} && make -j ${cpu_count} modules_install && make -j ${cpu_count} install && \
        kernel_stat=1 && echo "Kernel Installation Successful" && kernel_reboot=1 && ( echo -e "\nThe kernel is installed at $tgtkdir" )|| \
        ( echo "Kernel Installation Failed " )
	#grubby --set-default-index=0 ; \

}

function dis_selinux
{
        if [[ $(cat /etc/selinux/config | grep ^SELINUX= | cut -d= -f2 | tr -d ' ') != "disabled" ]] ; then
                sed -i "s/^SELINUX=.*/SELINUX=disabled/g" /etc/selinux/config
                echo "Disabled SELINUX in /etc/selinux/config file."
                reboot=1
        fi;
}


checkkernel

if [[ $ssl -eq 1 ]] ; then
	dis_selinux
fi

install_pahole
install_kernel

if [[ $kernel_reboot -eq 1 ]] ; then
	#echo -e "${WARNING}Please edit the grub config file to boot in to the installed kernel and reboot the machine $RESET | tee -a ${PWD}/deps.log"
	echo -e "${WARNING}Please edit the grub config file to boot in to the installed kernel and reboot the machine $RESET"
elif [[ $reboot -eq 1 ]] ; then
        #echo -e "$WARNING Please reboot the machine for the configuration changes to take effect $RESET | tee -a ${PWD}/deps.log"
        echo -e "$WARNING Please reboot the machine for the configuration changes to take effect $RESET"
fi

