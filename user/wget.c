/* wget.c - download a web page over HTTP (TCP port 80).
 *   wget example.com                 show the page
 *   wget http://example.com/ page.htm   save the body into a file
 *
 * All the network work is system calls: resolve (DNS), connect (TCP
 * handshake), send the request, recv until the server closes. HTTP/1.0
 * with "Connection: close" keeps it simple: the end of the data is the
 * end of the connection. (No HTTPS: that needs cryptography.) */
#include "user/ulib.h"

static int fail(const char *what, int32_t err) {
    print("wget: "); print(what); print(": "); print(strerror(err)); print("\n");
    return 1;
}

static void append(char *dst, int *n, int max, const char *s) {
    while (*s && *n < max - 1) dst[(*n)++] = *s++;
    dst[*n] = '\0';
}

int main(int argc, char **argv) {
    if (argc < 2) { print("Usage: wget <url> [file]   e.g. wget example.com\n"); return 1; }

    /* split "http://host:port/path" */
    const char *url = argv[1];
    if (strncmp(url, "http://", 7) == 0) url += 7;
    if (strncmp(url, "https://", 8) == 0) { print("wget: https needs encryption, which JahidOS does not have\n"); return 1; }
    char host[128];
    int hn = 0;
    while (*url && *url != '/' && *url != ':' && hn < (int)sizeof host - 1) host[hn++] = *url++;
    host[hn] = '\0';
    uint16_t port = 80;
    if (*url == ':') { url++; port = (uint16_t)atoi(url); while (*url >= '0' && *url <= '9') url++; }
    const char *path = *url ? url : "/";

    uint32_t ip;
    int32_t r = sys_resolve(host, &ip);
    if (r < 0) return fail(host, r);
    print("Connecting to "); print(host); print(" (");
    for (int i = 3; i >= 0; i--) { print_num((int32_t)(ip >> (8 * i) & 0xFF)); if (i) print("."); }
    print("), port "); print_num(port); print("...\n");

    int sd = sys_connect(ip, port);
    if (sd < 0) return fail("connect", sd);

    char req[512];
    int n = 0;
    req[0] = '\0';
    append(req, &n, sizeof req, "GET ");
    append(req, &n, sizeof req, path);
    append(req, &n, sizeof req, " HTTP/1.0\r\nHost: ");
    append(req, &n, sizeof req, host);
    append(req, &n, sizeof req, "\r\nUser-Agent: JahidOS-wget/1.0\r\nConnection: close\r\n\r\n");
    if ((r = sys_send(sd, req, (uint32_t)n)) < 0) return fail("send", r);

    int out = STDOUT;
    if (argc > 2) {
        out = sys_open(argv[2], O_WRITE | O_CREATE | O_TRUNC);
        if (out < 0) return fail(argv[2], out);
    }

    /* read: print the header lines, then pass the body on */
    static char buf[4096];
    int in_header = 1, match = 0;
    uint32_t body = 0;
    while ((r = sys_recv(sd, buf, sizeof buf)) > 0) {
        int start = 0;
        if (in_header) {
            for (int i = 0; i < r && in_header; i++) {
                match = (buf[i] == "\r\n\r\n"[match]) ? match + 1 : (buf[i] == '\r' ? 1 : 0);
                if (match == 4) { in_header = 0; start = i + 1; }
            }
            sys_write(STDOUT, buf, (uint32_t)(in_header ? r : start));   /* the headers, always on screen */
            if (in_header) continue;
        }
        sys_write(out, buf + start, (uint32_t)(r - start));
        body += (uint32_t)(r - start);
    }
    sys_sclose(sd);
    if (r < 0) return fail("recv", r);
    if (out != STDOUT) {
        if ((r = sys_close(out)) < 0) return fail(argv[2], r);
        print("Saved "); print_num((int32_t)body); print(" bytes to "); print(argv[2]); print("\n");
    } else {
        print("\n["); print_num((int32_t)body); print(" bytes]\n");
    }
    return 0;
}
