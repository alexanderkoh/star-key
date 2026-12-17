/* Build switches for the crypto code. On the SM83 (SDCC) the hot
 * primitives come from assembly; everywhere else the portable C runs. */
#ifndef CRYPTO_CONFIG_H
#define CRYPTO_CONFIG_H
#if defined(__SDCC) && !defined(CRYPTO_PORTABLE)
#define CRYPTO_SM83 1
#endif
#endif
