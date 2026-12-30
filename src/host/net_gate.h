/* The one gate in front of the internet, for tests: two switches from the environment that can only forbid, in every build (a release is what a round
 * runs). FFD_NO_NET: nothing goes out. FFD_NET_LOCAL_ONLY: only 127.0.0.1 passes (a test server). Set at all counts, "0" too: a slip forbids, never allows */
#pragma once
typedef enum { NET_GATE_OPEN, NET_GATE_LOCAL, NET_GATE_SHUT } net_gate_t;
net_gate_t net_gate(void);                           /* read once, at the first question; both set: SHUT */
const char *net_gate_name(net_gate_t g);             /* the switch's name for the log */
int net_gate_lets(net_gate_t g, const char *url);    /* 1 = may go out. The address is taken apart, then its host is compared; anything unclear is refused */
/* 1 = this address must not be opened in a browser (one line in the log). A folder (file://) is not the internet */
int net_gate_keeps_browser(net_gate_t g, const char *url);
