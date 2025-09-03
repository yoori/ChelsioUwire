#ifndef __OS_VXLAN_H__
#define __OS_VXLAN_H__

#include <net/vxlan.h>

#if !defined(HAS_VXLANHEADROOM)
/* Taken from:
 * 94d166c5318c ("vxlan: calculate correct header length for GPE")
 */
static inline int vxlan_headroom(u32 flags)
{
        /* VXLAN:     IP4/6 header + UDP + VXLAN + Ethernet header */
        /* VXLAN-GPE: IP4/6 header + UDP + VXLAN */
        return (flags & VXLAN_F_IPV6 ? sizeof(struct ipv6hdr) :
                                       sizeof(struct iphdr)) +
               sizeof(struct udphdr) + sizeof(struct vxlanhdr) +
               (flags & VXLAN_F_GPE ? 0 : ETH_HLEN);
}
#endif /*!defined(HAS_VXLANHEADROOM)*/

#endif /* ifndef __OS_UACCESS_H__ */
