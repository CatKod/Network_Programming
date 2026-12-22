/**
 * hw8_dns.c - DNS resolution helper for HW8 Bai 2.
 */
#include "hw8_dns.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static int looks_like_ipv4(const char *s) {
    int has_dot = 0;
    if (!s || *s == '\0') return 0;
    for (const char *p = s; *p != '\0'; p++) {
        if (*p == '.') {
            has_dot = 1;
        } else if (!isdigit((unsigned char)*p)) {
            return 0;
        }
    }
    return has_dot;
}

static void append_str(char *out, size_t out_size, size_t *pos, const char *s) {
    if (*pos >= out_size) return;
    int n = snprintf(out + *pos, out_size - *pos, "%s", s);
    if (n > 0) {
        size_t added = (size_t)n;
        if (*pos + added >= out_size) {
            *pos = out_size - 1;
        } else {
            *pos += added;
        }
    }
}

void hw8_resolve_query(const char *query, char *out, size_t out_size) {
    if (!out || out_size == 0) return;
    out[0] = '\0';

    if (!query || query[0] == '\0') {
        snprintf(out, out_size, "Not found information");
        return;
    }

    if (looks_like_ipv4(query)) {
        struct in_addr addr;
        if (inet_pton(AF_INET, query, &addr) != 1) {
            snprintf(out, out_size, "IP Address is invalid");
            return;
        }

        struct hostent *he = gethostbyaddr((const char *)&addr, sizeof(addr), AF_INET);
        if (he == NULL || he->h_name == NULL) {
            snprintf(out, out_size, "Not found information");
            return;
        }

        size_t pos = 0;
        append_str(out, out_size, &pos, "Official name: ");
        append_str(out, out_size, &pos, he->h_name);

        if (he->h_aliases != NULL && he->h_aliases[0] != NULL) {
            append_str(out, out_size, &pos, "\nAlias name:");
            for (int i = 0; he->h_aliases[i] != NULL; i++) {
                append_str(out, out_size, &pos, "\n");
                append_str(out, out_size, &pos, he->h_aliases[i]);
            }
        }
        return;
    }

    struct hostent *he = gethostbyname(query);
    if (he == NULL || he->h_addr_list == NULL || he->h_addr_list[0] == NULL) {
        snprintf(out, out_size, "Not found information");
        return;
    }

    char ip_buf[INET_ADDRSTRLEN];
    if (inet_ntop(AF_INET, he->h_addr_list[0], ip_buf, sizeof(ip_buf)) == NULL) {
        snprintf(out, out_size, "Not found information");
        return;
    }

    size_t pos = 0;
    append_str(out, out_size, &pos, "Official IP: ");
    append_str(out, out_size, &pos, ip_buf);

    if (he->h_addr_list[1] != NULL) {
        append_str(out, out_size, &pos, "\nAlias IP:");
        for (int i = 1; he->h_addr_list[i] != NULL; i++) {
            if (inet_ntop(AF_INET, he->h_addr_list[i], ip_buf, sizeof(ip_buf)) != NULL) {
                append_str(out, out_size, &pos, "\n");
                append_str(out, out_size, &pos, ip_buf);
            }
        }
    }
}
