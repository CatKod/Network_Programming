#ifndef HW8_DNS_H
#define HW8_DNS_H

#include <stddef.h>

#define HW8_DNS_BUF_SIZE 4096

/**
 * Resolve `query` (either an IPv4 address or a domain name) into `out` (max `out_size` bytes).
 * Output formats:
 *   - Domain found:
 *       Official IP: <ip>
 *       [Alias IP:\n<ip2>\n...]
 *   - IP found:
 *       Official name: <name>
 *       [Alias name:\n<alias1>\n...]
 *   - Invalid IPv4 syntax:
 *       IP Address is invalid
 *   - Not found:
 *       Not found information
 */
void hw8_resolve_query(const char *query, char *out, size_t out_size);

#endif /* HW8_DNS_H */
