/* Compatibility shim for tab5-pc / Route B on ESP-IDF 6.1.1.
 *
 * Mbed TLS 3.x (tf-psa-crypto layout) moved the public SHA-256 header from
 * <mbedtls/sha256.h> to <mbedtls/private/sha256.h>. The API (context type,
 * init/starts/update/finish/free) is unchanged, so a one-line forward is
 * enough. CONFIG_MBEDTLS_SHA256_C=1 in this project, so sha256.c is linked.
 */
#pragma once
#include <mbedtls/private/sha256.h>
