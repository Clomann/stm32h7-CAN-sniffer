/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : Target/lwipopts.h
  * Description        : This file overrides LwIP stack default configuration
  *                      done in opt.h file.
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2022 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Define to prevent recursive inclusion --------------------------------------*/
#ifndef __LWIPOPTS__H__
#define __LWIPOPTS__H__

#include "main.h"

/*-----------------------------------------------------------------------------*/
/* Current version of LwIP supported by CubeMx: 2.1.2 -*/
/*-----------------------------------------------------------------------------*/

/* Within 'USER CODE' section, code will be kept by default at each generation */
/* USER CODE BEGIN 0 */

/* USER CODE END 0 */

#ifdef __cplusplus
extern "C"
#endif

    /* linker symbols defined in STM32H745ZITX_FLASH.ld */
    extern uint8_t __lwip_heap_start[];
extern uint8_t __lwip_heap_end[];

/* STM32CubeMX Specific Parameters (not defined in opt.h) ---------------------*/
/* Parameters set in STM32CubeMX LwIP Configuration GUI -*/
/*----- WITH_RTOS enabled (Since FREERTOS is set) -----*/
#define WITH_RTOS 0

#define SYS_LIGHTWEIGHT_PROT    0
#define LWIP_NETCONN            0
#define LWIP_SOCKET             0
#define LWIP_TIMERS             1
#define LWIP_TCPIP_CORE_LOCKING 0

/*----- CHECKSUM_BY_HARDWARE enabled -----*/
#define CHECKSUM_BY_HARDWARE 1
/*-----------------------------------------------------------------------------*/

/* LwIP Stack Parameters (modified compared to initialization value in opt.h) -*/
/* Parameters set in STM32CubeMX LwIP Configuration GUI -*/
/*----- Default value in ETH configuration GUI in CubeMx: 1524 -----*/
#define ETH_RX_BUFFER_SIZE 1536
/*----- Value in opt.h for MEM_ALIGNMENT: 1 -----*/
#define MEM_ALIGNMENT 4
/*----- Default Value for MEM_SIZE: 1600 ---*/
/* lwipopts.h */
#define MEM_SIZE LWIP_HEAP_SIZE
/*----- Default Value for H7 devices: 0x30044000 -----*/
#define LWIP_RAM_HEAP_POINTER ((void *)__lwip_heap_start)
/*----- Value supported for H7 devices: 1 -----*/
#define LWIP_SUPPORT_CUSTOM_PBUF 1
/*----- Value in opt.h for LWIP_ETHERNET: LWIP_ARP || PPPOE_SUPPORT -*/
#define LWIP_ETHERNET 1
/*----- Value in opt.h for LWIP_DNS_SECURE: (LWIP_DNS_SECURE_RAND_XID | LWIP_DNS_SECURE_NO_MULTIPLE_OUTSTANDING | LWIP_DNS_SECURE_RAND_SRC_PORT) -*/
#define LWIP_DNS_SECURE 7
/*----- Default Value for TCP_MSS: 536 ---*/
#define TCP_MSS 1460
/*----- Default Value for TCP_SND_BUF: 2920 ---*/
#define TCP_SND_BUF 5840
/*----- Default Value for TCP_SND_QUEUELEN: 17 ---*/
#define TCP_SND_QUEUELEN 16
/*----- Value in opt.h for LWIP_NETIF_LINK_CALLBACK: 0 -----*/
#define LWIP_NETIF_LINK_CALLBACK 1
/*----- Value in opt.h for TCPIP_THREAD_STACKSIZE: 0 -----*/
#define TCPIP_THREAD_STACKSIZE 2048
/*----- Value in opt.h for TCPIP_THREAD_PRIO: 1 -----*/
#define TCPIP_THREAD_PRIO 24
/*----- Value in opt.h for TCPIP_MBOX_SIZE: 0 -----*/
#define TCPIP_MBOX_SIZE 6
/*----- Value in opt.h for SLIPIF_THREAD_STACKSIZE: 0 -----*/
#define SLIPIF_THREAD_STACKSIZE 1024
/*----- Value in opt.h for SLIPIF_THREAD_PRIO: 1 -----*/
#define SLIPIF_THREAD_PRIO 3
/*----- Value in opt.h for DEFAULT_THREAD_STACKSIZE: 0 -----*/
#define DEFAULT_THREAD_STACKSIZE 2048
/*----- Value in opt.h for DEFAULT_THREAD_PRIO: 1 -----*/
#define DEFAULT_THREAD_PRIO 3
/*----- Value in opt.h for DEFAULT_UDP_RECVMBOX_SIZE: 0 -----*/
#define DEFAULT_UDP_RECVMBOX_SIZE 6
/*----- Value in opt.h for DEFAULT_TCP_RECVMBOX_SIZE: 0 -----*/
#define DEFAULT_TCP_RECVMBOX_SIZE 6
/*----- Value in opt.h for DEFAULT_ACCEPTMBOX_SIZE: 0 -----*/
#define DEFAULT_ACCEPTMBOX_SIZE 6
/*----- Value in opt.h for RECV_BUFSIZE_DEFAULT: INT_MAX -----*/
#define RECV_BUFSIZE_DEFAULT 2000000000
/*----- Value in opt.h for LWIP_STATS: 1 -----*/
#define LWIP_STATS 0
/*----- Value in opt.h for CHECKSUM_GEN_IP: 1 -----*/
#define CHECKSUM_GEN_IP 0
/*----- Value in opt.h for CHECKSUM_GEN_UDP: 1 -----*/
#define CHECKSUM_GEN_UDP 0
/*----- Value in opt.h for CHECKSUM_GEN_TCP: 1 -----*/
#define CHECKSUM_GEN_TCP 0
/*----- Value in opt.h for CHECKSUM_GEN_ICMP6: 1 -----*/
#define CHECKSUM_GEN_ICMP6 0
/*----- Value in opt.h for CHECKSUM_CHECK_IP: 1 -----*/
#define CHECKSUM_CHECK_IP 0
/*----- Value in opt.h for CHECKSUM_CHECK_UDP: 1 -----*/
#define CHECKSUM_CHECK_UDP 0
/*----- Value in opt.h for CHECKSUM_CHECK_TCP: 1 -----*/
#define CHECKSUM_CHECK_TCP 0
/*----- Value in opt.h for CHECKSUM_CHECK_ICMP6: 1 -----*/
#define CHECKSUM_CHECK_ICMP6 0

#define LWIP_DHCP  1
#define LWIP_HTTPD 0

/** Set this to 1 to support CGI */
#define LWIP_HTTPD_CGI 1

/** Set this to 1 to support SSI (Server-Side-Includes) */
#define LWIP_HTTPD_SSI 1

#define LWIP_TCP 1

#define HTTPD_USE_CUSTOM_FSDATA      1
#define LWIP_HTTPD_CUSTOM_FILES      1 /* enable custom GET handlers */
#define LWIP_HTTPD_DYNAMIC_FILE_READ 1
#define LWIP_HTTPD_DYNAMIC_HEADERS   1
/* Custom files may wait for the application (fs_canread_custom,
 * fs_read_async_custom): deferred routes and the log download. */
#define LWIP_HTTPD_FS_ASYNC_READ 1
#define LWIP_HTTPD_FILE_STATE    0

#define LWIP_HTTPD_SSI_INCLUDE_TAG 1

#define LWIP_HTTPD_SUPPORT_POST           1 /* enable custom POST handlers */
#define HTTPD_USE_MEM_POOL                1U
#define MEMP_NUM_PARALLEL_HTTPD_CONNS     8U
#define MEMP_NUM_PARALLEL_HTTPD_SSI_CONNS 8U
#define LWIP_HTTPD_POST_MANUAL_WND        1U
/* Keep long-running firmware uploads alive while still releasing failed sockets quickly. */
#define HTTPD_MAX_RETRIES 180U

/* One TCP PCB per httpd connection plus one: lwIP's default (5) dropped SYNs
 * from the 6th parallel connection on without an answer. With the spare PCB
 * a connection beyond the httpd limit is accepted and reset by httpd at once. */
#define MEMP_NUM_TCP_PCB (MEMP_NUM_PARALLEL_HTTPD_CONNS + 1U)

// mDNS to use .local hostname

#define LWIP_NETIF_STATUS_CALLBACK     1 /* Enable the callback */
#define LWIP_NETIF_EXT_STATUS_CALLBACK 1
#define LWIP_MDNS_RESPONDER            1 /* Enable mDNS */
#define LWIP_IGMP                      1 /* For multicast support */
#define LWIP_UDP                       1
#define LWIP_NETIF_HOSTNAME            1 /* For hostname in DHCP/netif */
#define LWIP_NUM_NETIF_CLIENT_DATA                                             \
    (LWIP_MDNS_RESPONDER + LWIP_IGMP) /* Client data */
#define MEMP_NUM_IGMP_GROUP            8 /* Max multicast groups */
#define MDNS_RESP_USENETIF_EXTCALLBACK 1
/* mDNS probing (mdns.c) and the mDNS kick timer (app_mdns.c) use sys_timeout()
 * on top of the timers lwIP counts for its own modules. */
#define MEMP_NUM_SYS_TIMEOUT (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 2)

/*-----------------------------------------------------------------------------*/
/* USER CODE BEGIN 1 */
/* ETH_CODE: first 2 macros solve errno issue with GCC 10 and ST LwIP
 * LWIPERF_CHECK_RX_DATA enables data check for iperf. Removing it might improve performance.
 */
#undef LWIP_PROVIDE_ERRNO
#define LWIP_ERRNO_STDINCLUDE
#define LWIPERF_CHECK_RX_DATA 1

/* ETH_CODE: macro and prototypes for proper (hopefuly?)
 * multithreading support
 */
#define LOCK_TCPIP_CORE   sys_lock_tcpip_core
#define UNLOCK_TCPIP_CORE sys_unlock_tcpip_core

#define LWIP_ASSERT_CORE_LOCKED sys_check_core_locking
#define LWIP_MARK_TCPIP_THREAD  sys_mark_tcpip_thread

void sys_lock_tcpip_core(void);
void sys_unlock_tcpip_core(void);

void sys_check_core_locking(void);
void sys_mark_tcpip_thread(void);

/* USER CODE END 1 */

#ifdef __cplusplus

#endif
#endif /*__LWIPOPTS__H__ */
