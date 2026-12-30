/* Is this text really from us? Signatures as minisign writes them (Ed25519 over BLAKE2b, "ED"), checked with Monocypher. Only public keys are here; the
 * secret half is never on a build machine. Two keys: the one in use and the spare one for the day the first is lost */
#pragma once
#include <stddef.h>
#include <stdint.h>
int update_sig_ok(const uint8_t *text, size_t n, const char *sig, size_t sig_n);                       /* 1 = signed with one of our keys */
int update_sig_ready(void);                                                                            /* 1 = this build has a key at all */
/* one key, as in minisign's .pub file (its second line, 56 letters); sig: the whole .minisig file */
int update_sig_check(const char *key, const uint8_t *text, size_t n, const char *sig, size_t sig_n);
