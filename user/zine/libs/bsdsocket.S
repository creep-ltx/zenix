/* SPDX-License-Identifier: GPL-2.0-only */
/* bsdsocket.library's start and vectors for the guest runtime (docs/d57-zine-guest.md 25). Every opener gets a base of
 * its own (bsdsocket.c c_BsOpen), so each function has its base (a6) as its last argument. */
#include "zlib.i"
    LIBRARY bsdsocket.library, 4, 1, "bsdsocket 4.1 (30.12.2026) Zenix guest", c_bs_init
    .irp f, socket, bind, listen, accept, connect, sendto, send, recvfrom, recv, shutdown, setsockopt, getsockopt, getsockname, getpeername, IoctlSocket, CloseSocket, WaitSelect, SetSocketSignals, getdtablesize, ObtainSocket, ReleaseSocket, ReleaseCopyOfSocket, Errno, SetErrnoPtr, Inet_NtoA, inet_addr, Inet_LnaOf, Inet_NetOf, Inet_MakeAddr, inet_network, gethostbyname, gethostbyaddr, getnetbyname, getnetbyaddr, getservbyname, getservbyport, getprotobyname, getprotobynumber, vsyslog, Dup2Socket, sendmsg, recvmsg, gethostname, gethostid, SocketBaseTagList, GetSocketEvents
    VEC bs_\f                       /* -30 (socket) to -300 (GetSocketEvents) */
    .endr
    .rept 9
    VEC bs_none                     /* reserved */
    .endr
    VEC bs_setup                    /* -360 (the tenth reserved) private: the runtime's half in a0 */
    .rept 84
    VEC 0                           /* Roadshow's own, from -366: the runtime's stop line */
    .endr
    ENDLIB
bs_none:
    moveq   #0,%d0
    rts
    CF  bs_setup, c_bs_setup, 1, %a0
    .globl  bs_open, bs_close       /* put into the vectors by c_bs_init */
    CF  bs_open, c_BsOpen, 1, %a6
    CF  bs_close, c_BsClose, 1, %a6
    CF  bs_socket, c_socket, 4, %d0, %d1, %d2, %a6
    CF  bs_bind, c_bind, 4, %d0, %a0, %d1, %a6
    CF  bs_listen, c_listen, 3, %d0, %d1, %a6
    CF  bs_accept, c_accept, 4, %d0, %a0, %a1, %a6
    CF  bs_connect, c_connect, 4, %d0, %a0, %d1, %a6
    CF  bs_sendto, c_sendto, 7, %d0, %a0, %d1, %d2, %a1, %d3, %a6
    CF  bs_send, c_send, 5, %d0, %a0, %d1, %d2, %a6
    CF  bs_recvfrom, c_recvfrom, 7, %d0, %a0, %d1, %d2, %a1, %a2, %a6
    CF  bs_recv, c_recv, 5, %d0, %a0, %d1, %d2, %a6
    CF  bs_shutdown, c_shutdown, 3, %d0, %d1, %a6
    CF  bs_setsockopt, c_setsockopt, 6, %d0, %d1, %d2, %a0, %d3, %a6
    CF  bs_getsockopt, c_getsockopt, 6, %d0, %d1, %d2, %a0, %a1, %a6
    CF  bs_getsockname, c_getsockname, 4, %d0, %a0, %a1, %a6
    CF  bs_getpeername, c_getpeername, 4, %d0, %a0, %a1, %a6
    CF  bs_IoctlSocket, c_IoctlSocket, 4, %d0, %d1, %a0, %a6
    CF  bs_CloseSocket, c_CloseSocket, 2, %d0, %a6
    CF  bs_WaitSelect, c_WaitSelect, 7, %d0, %a0, %a1, %a2, %a3, %d1, %a6
    CF  bs_SetSocketSignals, c_SetSocketSignals, 4, %d0, %d1, %d2, %a6
    CF  bs_getdtablesize, c_getdtablesize, 0
    CF  bs_ObtainSocket, c_ObtainSocket, 5, %d0, %d1, %d2, %d3, %a6
    CF  bs_ReleaseSocket, c_ReleaseSocket, 3, %d0, %d1, %a6
    CF  bs_ReleaseCopyOfSocket, c_ReleaseCopyOfSocket, 3, %d0, %d1, %a6
    CF  bs_Errno, c_Errno, 1, %a6
    CF  bs_SetErrnoPtr, c_SetErrnoPtr, 3, %a0, %d0, %a6
    CF  bs_Inet_NtoA, c_Inet_NtoA, 2, %d0, %a6
    CF  bs_inet_addr, c_inet_addr, 1, %a0
    CF  bs_Inet_LnaOf, c_Inet_LnaOf, 1, %d0
    CF  bs_Inet_NetOf, c_Inet_NetOf, 1, %d0
    CF  bs_Inet_MakeAddr, c_Inet_MakeAddr, 2, %d0, %d1
    CF  bs_inet_network, c_inet_network, 1, %a0
    CF  bs_gethostbyname, c_gethostbyname, 2, %a0, %a6
    CF  bs_gethostbyaddr, c_gethostbyaddr, 4, %a0, %d0, %d1, %a6
    CF  bs_getnetbyname, c_getnet, 1, %a6
    CF  bs_getnetbyaddr, c_getnet, 1, %a6
    CF  bs_getservbyname, c_getservbyname, 3, %a0, %a1, %a6
    CF  bs_getservbyport, c_getservbyport, 3, %d0, %a0, %a6
    CF  bs_getprotobyname, c_getprotobyname, 2, %a0, %a6
    CF  bs_getprotobynumber, c_getprotobynumber, 2, %d0, %a6
    CF  bs_vsyslog, c_vsyslog, 2, %d0, %a0
    CF  bs_Dup2Socket, c_Dup2Socket, 3, %d0, %d1, %a6
    CF  bs_sendmsg, c_sendmsg, 4, %d0, %a0, %d1, %a6
    CF  bs_recvmsg, c_recvmsg, 4, %d0, %a0, %d1, %a6
    CF  bs_gethostname, c_gethostname, 3, %a0, %d0, %a6
    CF  bs_gethostid, c_gethostid, 0
    CF  bs_SocketBaseTagList, c_SocketBaseTagList, 2, %a0, %a6
    CF  bs_GetSocketEvents, c_GetSocketEvents, 2, %a0, %a6
/* bs_cb(fn, fd, action): the program's descriptor callback (SBTC_FDCALLBACK): d0 and d1, and on the stack for one
 * written in C with its arguments there */
    .globl  bs_cb
bs_cb:
    movem.l %d2-%d7/%a2-%a6,-(%sp)
    move.l  48(%sp),%a0
    move.l  52(%sp),%d0
    move.l  56(%sp),%d1
    move.l  %d1,-(%sp)
    move.l  %d0,-(%sp)
    jsr     (%a0)
    addq.l  #8,%sp
    movem.l (%sp)+,%d2-%d7/%a2-%a6
    rts
