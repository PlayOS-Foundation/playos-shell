/**
 * screen_network.c — Wi-Fi panel for the Settings screen (Sprint 16, T6)
 *
 * Lives inside Settings → Network. Shows the radio's state, the scan list with
 * signal + security, and a passphrase entry via an on-screen keyboard.
 *
 * Every action goes over the trusted control socket:
 *   shell → control.sock → playos-init → playos-net → wpa_supplicant
 * The shell never talks to wpa_supplicant, and never opens the bridge socket.
 *
 * Scanning is the one slow request (seconds, and the control protocol is
 * synchronous), so it runs in a forked child and the reply arrives through a
 * pipe — the UI keeps drawing "Scanning…" instead of freezing for ~3s.
 *
 * SPDX-License-Identifier: MIT
 */
#include "shell.h"
#include "playos/playos_logging.h"
#include "playos/playos_input.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NET_MAX_AP    32
#define NET_SSID_MAX  64
#define NET_PASS_MAX  63
#define NET_JSON_MAX  16384
#define NET_RESCAN_S  20.0      /* idle refresh */
#define NET_STATUS_S  3.0       /* link-state poll */
#define NET_VISIBLE   6         /* rows shown at once (leave room for header) */

typedef struct {
    char ssid[NET_SSID_MAX];
    char security[16];
    int  dbm;
    int  saved;             /* S48: a stored profile exists for this SSID */
} net_ap;

static struct {
    net_ap ap[NET_MAX_AP];
    int    count;
    int    cursor;
    int    top;                 /* first visible row */

    int    scanning;
    int    have_scanned;
    double next_scan;

    /* link state, polled from NetworkStatus */
    char   state[24];
    char   ssid[NET_SSID_MAX];
    char   ip[64];        /* Wi-Fi address, from NetworkStatus */
    char   lan_ip[64];    /* wired address, read from the kernel */
    double next_status;

    /* passphrase entry (Sprint 17: the system OSK owns the keyboard) */
    int    kb_open;
    int    osk_req;             /* a text request is in flight */
    char   pass[NET_PASS_MAX + 1];
    int    pass_len;

    char   message[96];
    char   last_message[96];
    double message_at;
    int    message_error;

    /* Connect attempt (Sprint 33 hotfix): a wrong PSK makes wpa_supplicant
     * cycle ASSOCIATING/4WAY_HANDSHAKE indefinitely, so the UI used to show
     * "connecting" forever. Track the attempt and fail it with a reason. */
    int    attempt_active;
    int    attempt_failed;
    int    attempt_got_connecting;
    double attempt_started;
    double attempt_deadline;
    char   attempt_ssid[NET_SSID_MAX];

    /* Rows the list can actually show, recomputed every draw from the real
     * viewport height (a fixed count put the cursor off the bottom). */
    int    visible;
} g;

static int has_wireless_iface(void);

/* ── small helpers ────────────────────────────────────────────────────── */

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Copy "key":"value" out of a flat JSON object. */
/* Scan results carry "saved" as a JSON boolean, not a string — using json_str()
 * on it silently always failed, so every saved network still asked for its key
 * (S48, found on device). */
static int json_bool_field(const char *json, const char *key)
{
    char pat[48];
    const char *p;

    snprintf(pat, sizeof(pat), "\"%s\"", key);
    p = strstr(json, pat);
    if (!p)
        return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p)
        return 0;
    p++;
    while (*p == ' ' || *p == '\t')
        p++;
    return strncmp(p, "true", 4) == 0;
}

static int json_str(const char *json, const char *key, char *out, size_t out_sz)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":\"", key);

    const char *p = strstr(json, pat);
    if (!p)
        return -1;
    p += strlen(pat);

    size_t j = 0;
    while (*p && *p != '"' && j + 1 < out_sz) {
        if (*p == '\\' && p[1])
            p++;
        out[j++] = *p++;
    }
    out[j] = '\0';
    return 0;
}

static int json_int(const char *json, const char *key, int *out)
{
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\":", key);

    const char *p = strstr(json, pat);
    if (!p)
        return -1;
    *out = atoi(p + strlen(pat));
    return 0;
}

/* Parse {"v":1,"type":"ScanResults","networks":[{...},...]}. */
static void parse_networks(const char *json)
{
    int n = 0;
    const char *p = strstr(json, "\"networks\"");
    if (!p)
        return;

    p = strchr(p, '[');
    if (!p)
        return;
    p++;

    while (*p && n < NET_MAX_AP) {
        if (*p == ']')
            break;
        if (*p != '{') {
            p++;
            continue;
        }

        const char *end = strchr(p, '}');
        if (!end)
            break;

        char obj[256];
        size_t len = (size_t)(end - p) + 1;
        if (len >= sizeof(obj))
            len = sizeof(obj) - 1;
        memcpy(obj, p, len);
        obj[len] = '\0';

        char ssid[NET_SSID_MAX] = {0};
        char sec[16] = {0};
        int dbm = 0;
        int saved = 0;

        json_str(obj, "ssid", ssid, sizeof(ssid));
        json_str(obj, "security", sec, sizeof(sec));
        json_int(obj, "signal_dbm", &dbm);
        saved = json_bool_field(obj, "saved");

        if (ssid[0]) {
            snprintf(g.ap[n].ssid, sizeof(g.ap[n].ssid), "%s", ssid);
            snprintf(g.ap[n].security, sizeof(g.ap[n].security), "%s",
                     sec[0] ? sec : "open");
            g.ap[n].dbm = dbm;
            g.ap[n].saved = saved;
            n++;
        }

        p = end + 1;
    }

    g.count = n;
    if (g.cursor >= g.count)
        g.cursor = g.count > 0 ? g.count - 1 : 0;
    if (g.top > g.cursor)
        g.top = g.cursor;
}

/* ── requests (control.sock, via init's relay) ────────────────────────── */

static pid_t g_scan_pid = -1;
static int   g_scan_fd = -1;
static char  g_scan_buf[NET_JSON_MAX];
static size_t g_scan_len;

static void scan_start(void)
{
    if (g.scanning || g_scan_pid > 0)
        return;

    g_scan_buf[0] = '\0';
    g_scan_len = 0;

    int pfd[2];
    if (pipe(pfd) != 0)
        return;

    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return;
    }

    if (pid == 0) {
        /* Child: make the request and hand the result to the parent.
         *
         * Deliberately allocation-free (this is a fork of a threaded process —
         * the audio thread can hold the allocator lock across the fork) and
         * deliberately talkative: the first line is the request's return value,
         * so a failure here is diagnosable from the parent's log instead of
         * just surfacing as "scan failed". */
        close(pfd[0]);

        /* The runtime library signals success with 0 and leaves the JSON in the
         * buffer, NUL-terminated — it does NOT return a length. Reading it as a
         * length made every successful scan look like a failure. */
        int rc = -1;
#ifdef PLAYOS_TRUSTED_IPC
        rc = playos_trusted_scan_networks(-1, g_scan_buf, sizeof(g_scan_buf));
#endif
        size_t len = (rc >= 0) ? strlen(g_scan_buf) : 0;

        char hdr[48];
        int hl = snprintf(hdr, sizeof(hdr), "rc=%d len=%zu\n", rc, len);
        if (hl > 0) {
            ssize_t w = write(pfd[1], hdr, (size_t)hl);
            (void)w;
        }
        if (len > 0) {
            ssize_t w = write(pfd[1], g_scan_buf, len);
            (void)w;
        }

        _exit(0);
    }

    close(pfd[1]);
    g_scan_fd = pfd[0];
    fcntl(g_scan_fd, F_SETFL, O_NONBLOCK);
    g_scan_pid = pid;
    g.scanning = 1;
}

/* Non-blocking: collect the child's JSON, then reap it. */
static void scan_poll(void)
{
    if (g_scan_pid <= 0)
        return;

    for (;;) {
        char tmp[1024];
        ssize_t n = read(g_scan_fd, tmp, sizeof(tmp));

        if (n > 0) {
            if (g_scan_len + (size_t)n < sizeof(g_scan_buf)) {
                memcpy(g_scan_buf + g_scan_len, tmp, (size_t)n);
                g_scan_len += (size_t)n;
                g_scan_buf[g_scan_len] = '\0';
            }
            continue;
        }

        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;                     /* still running */
        break;                          /* EOF or error */
    }

    int status = 0;
    waitpid(g_scan_pid, &status, 0);
    close(g_scan_fd);
    g_scan_fd = -1;
    g_scan_pid = -1;
    g.scanning = 0;
    g.next_scan = now_s() + NET_RESCAN_S;

    if (WIFSIGNALED(status))
        PLAYOS_LOG_W("net", "scan child killed by signal %d", WTERMSIG(status));
    else
        PLAYOS_LOG_I("net", "scan child exited with %d", WEXITSTATUS(status));

    /* Child's wire format: "rc=<int> len=<n>\n" then the JSON body. Log both
     * either way, so a failure is diagnosable from the log and not only from a
     * message on screen. */
    int ret = -1;
    size_t blen = 0;
    char *body = strchr(g_scan_buf, '\n');
    int have_hdr = (g_scan_len > 0 &&
                    sscanf(g_scan_buf, "rc=%d len=%zu", &ret, &blen) == 2);

    if (have_hdr)
        PLAYOS_LOG_I("net", "scan child: rc=%d, %zu byte body", ret, blen);
    else
        PLAYOS_LOG_W("net", "scan child: %zu bytes, no header (crashed?)",
                     g_scan_len);

    if (have_hdr && ret == 0 && body && body[1]) {
        parse_networks(body + 1);
        g.have_scanned = 1;
        PLAYOS_LOG_I("net", "scan: %d network(s)", g.count);
        g.message_error = 0;
        snprintf(g.message, sizeof(g.message), "%d network(s)", g.count);
    } else if (!have_hdr && g_scan_len == 0) {
        g.message_error = 1;
        snprintf(g.message, sizeof(g.message), "Scan helper died");
    } else if (!has_wireless_iface()) {
        g.message_error = 1;
        snprintf(g.message, sizeof(g.message), "No wireless interface");
    } else {
        g.message_error = 1;
        snprintf(g.message, sizeof(g.message),
                 "Scan failed (request returned %d)", ret);
    }
}

/* The wired (LAN) address is kernel state, not playos-net state: dhcpcd owns
 * that interface, so read it directly. Wi-Fi names start with "wl"; any other
 * non-loopback interface that is up with an IPv4 is the wired link. */
static void update_lan_ip(void)
{
    struct ifaddrs *ifs = NULL;

    g.lan_ip[0] = '\0';

    if (getifaddrs(&ifs) != 0)
        return;

    for (struct ifaddrs *ifa = ifs; ifa != NULL; ifa = ifa->ifa_next) {
        const struct sockaddr_in *sin;

        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;
        if (!(ifa->ifa_flags & IFF_UP) || (ifa->ifa_flags & IFF_LOOPBACK))
            continue;
        if (strncmp(ifa->ifa_name, "wl", 2) == 0)
            continue;   /* wireless: reported by NetworkStatus */

        sin = (const struct sockaddr_in *)ifa->ifa_addr;
        if (inet_ntop(AF_INET, &sin->sin_addr, g.lan_ip, sizeof(g.lan_ip)))
            break;
    }

    freeifaddrs(ifs);
}

/* Fast requests: safe to run inline. */
static void
message_sync(void)
{
    if (strcmp(g.message, g.last_message) != 0) {
        snprintf(g.last_message, sizeof(g.last_message), "%s", g.message);
        g.message_at = now_s();
    }
}

int
net_message_is_error(void)
{
    return g.message_error || g.attempt_failed;
}

double
net_message_age(void)
{
    if (!g.message[0] || g.message_at <= 0.0)
        return 1.0e9;
    return now_s() - g.message_at;
}

static int
has_wireless_iface(void)
{
    struct if_nameindex *ifs = if_nameindex();
    int found = 0;

    if (!ifs)
        return 0;
    for (struct if_nameindex *p = ifs; p->if_index != 0; p++) {
        if (strncmp(p->if_name, "wl", 2) == 0) {
            found = 1;
            break;
        }
    }
    if_freenameindex(ifs);
    return found;
}

static void attempt_fail(const char *why)
{
    g.attempt_active = 0;
    g.attempt_failed = 1;
    g.message_error = 1;
    snprintf(g.message, sizeof(g.message), "Connect failed: %s", why);
    PLAYOS_LOG_W("net", "connect attempt failed: %s", why);

#ifdef PLAYOS_TRUSTED_IPC
    /* Stop wpa_supplicant from retrying a bad credential. */
    static char buf[256];
    (void)playos_trusted_disconnect_network(-1, buf, sizeof(buf));
#endif
}

static void status_poll(void)
{
    g.next_status = now_s()
                  + (g.attempt_active ? 1.0 : NET_STATUS_S);

    update_lan_ip();

#ifdef PLAYOS_TRUSTED_IPC
    static char buf[1024];
    if (playos_trusted_network_status(-1, buf, sizeof(buf)) < 0)
        return;

    char st[24] = {0}, ssid[NET_SSID_MAX] = {0}, ip[64] = {0};
    json_str(buf, "state", st, sizeof(st));
    json_str(buf, "ssid", ssid, sizeof(ssid));
    json_str(buf, "ip", ip, sizeof(ip));

    if (st[0])
        snprintf(g.state, sizeof(g.state), "%s", st);
    snprintf(g.ssid, sizeof(g.ssid), "%s", ssid);
    snprintf(g.ip, sizeof(g.ip), "%s", ip);

    if (g.attempt_active) {
        double now = now_s();

        if (strcmp(g.state, "connected") == 0) {
            g.attempt_active = 0;
            g.attempt_failed = 0;
            snprintf(g.message, sizeof(g.message), "Connected to %.40s",
                     g.ssid[0] ? g.ssid : g.attempt_ssid);
        } else if (strcmp(g.state, "failed") == 0) {
            attempt_fail("authentication rejected");
        } else if (strcmp(g.state, "connecting") == 0) {
            g.attempt_got_connecting = 1;
        } else if (g.attempt_got_connecting &&
                   now - g.attempt_started > 3.0) {
            attempt_fail("wrong passphrase or out of range");
        }

        if (g.attempt_active && now > g.attempt_deadline)
            attempt_fail("timed out");
    }
#endif
}

/* Defined below; connect_to() falls back to it when no key is stored. */
static void pass_request(const net_ap *ap);

static void connect_to(const net_ap *ap, const char *psk)
{
    g.message_error = 0;
    snprintf(g.message, sizeof(g.message), "Connecting to %.40s...", ap->ssid);

#ifdef PLAYOS_TRUSTED_IPC
    static char buf[1024];
    int rc = playos_trusted_connect_network(-1, ap->ssid, psk, ap->security,
                                            buf, sizeof(buf));
    if (rc < 0) {
        g.message_error = 1;
        snprintf(g.message, sizeof(g.message), "Connect request failed");
        return;
    }

    if (strstr(buf, "ConnectNetworkError")) {
        char reason[48] = {0};
        json_str(buf, "reason", reason, sizeof(reason));

        /* S48: the daemon has no stored key for this SSID — that is the one
         * case that should open the keyboard, and it is not an error. */
        if (strcmp(reason, "no_credentials") == 0) {
            pass_request(ap);
            return;
        }

        g.message_error = 1;
        snprintf(g.message, sizeof(g.message), "Failed: %s",
                 reason[0] ? reason : "unknown");
        PLAYOS_LOG_W("net", "connect '%.40s' refused: %s", ap->ssid,
                     reason[0] ? reason : "unknown");
        return;
    }

    g.attempt_active = 1;
    g.attempt_failed = 0;
    g.attempt_got_connecting = 0;
    g.attempt_started = now_s();
    g.attempt_deadline = g.attempt_started + 20.0;
    snprintf(g.attempt_ssid, sizeof(g.attempt_ssid), "%s", ap->ssid);
    g.next_status = 0.0;   /* poll the new state immediately */

    PLAYOS_LOG_I("shell", "net: connecting to '%.40s' (%s)", ap->ssid,
                 ap->security);
    g.next_status = 0.0;        /* refresh the state line immediately */
#endif
}

static void disconnect_radio(void)
{
#ifdef PLAYOS_TRUSTED_IPC
    static char buf[512];
    playos_trusted_disconnect_network(-1, buf, sizeof(buf));
    g.message_error = 0;
    snprintf(g.message, sizeof(g.message), "Disconnected");
    g.attempt_active = 0;
    g.attempt_failed = 0;
    g.next_status = 0.0;
#endif
}

/* ── passphrase entry (Sprint 17: the system OSK) ─────────────────────── */

/* The shell no longer draws its own keyboard. It asks the compositor for the
 * system on-screen keyboard — rendered by the overlay, so an untrusted game
 * cannot present a fake one — and mirrors the text it returns into its field.
 * While the request is in flight the OSK owns the controller, so the shell
 * suspends its own input handling (see screen_network_update). */
static void pass_request(const net_ap *ap)
{
    PlayOSTextRequest req;

    g.pass_len = 0;
    g.pass[0]  = '\0';
    g.kb_open  = 1;
    g.message_error = 0;

    req.prompt  = ap->ssid;
    req.max_len = NET_PASS_MAX;
    req.masked  = 1;

    g.osk_req = (playos_input_request_text(&req) == 0);
    if (g.osk_req) {
        snprintf(g.message, sizeof(g.message), "Passphrase for %.40s",
                 ap->ssid);
    } else {
        g.kb_open = 0;
        snprintf(g.message, sizeof(g.message),
                 "On-screen keyboard unavailable");
    }
}

/* ── public API ───────────────────────────────────────────────────────── */

void screen_network_enter(struct playos_shell *s)
{
    (void)s;

    memset(&g, 0, sizeof(g));
    snprintf(g.state, sizeof(g.state), "off");
    scan_start();
}

void screen_network_update(struct playos_shell *s)
{
    /* Sprint 17: while the system OSK is up it owns the controller, so the
     * shell suspends its own input handling and only mirrors the text the OSK
     * returns. The compositor raised the overlay over this shell screen. */
    if (g.osk_req) {
        PlayOSTextEvent ev;

        while (playos_input_poll_text(&ev)) {
            if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
                snprintf(g.pass, sizeof(g.pass), "%.*s", (int)sizeof(g.pass) - 1, ev.text);
                g.pass_len = (int)strlen(g.pass);
            } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
                snprintf(g.pass, sizeof(g.pass), "%.*s", (int)sizeof(g.pass) - 1, ev.text);
                g.pass_len = (int)strlen(g.pass);
                g.osk_req  = 0;
                g.kb_open  = 0;
                if (g.pass_len > 0 && g.count > 0)
                    connect_to(&g.ap[g.cursor], g.pass);
                else
                    snprintf(g.message, sizeof(g.message), "Empty passphrase");
            } else {
                g.osk_req = 0;
                g.kb_open = 0;
                snprintf(g.message, sizeof(g.message), "Cancelled");
            }
        }

        return;
    }

    scan_poll();

    if (now_s() >= g.next_status)
        status_poll();

    if (!g.scanning && now_s() >= g.next_scan)
        scan_start();

    /* List navigation. */
    if (g.count > 0) {
        if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_UP)) {
            if (g.cursor > 0)
                g.cursor--;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_DPAD_DOWN)) {
            if (g.cursor + 1 < g.count)
                g.cursor++;
        } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_SOUTH)) {
            const net_ap *ap = &g.ap[g.cursor];
            if (ap->saved || strcmp(ap->security, "open") == 0) {
                connect_to(ap, "");   /* the daemon substitutes the stored key */
            } else {
                pass_request(ap);
            }
        }
    }

    if (shell_input_button_pressed(s, PLAYOS_BUTTON_NORTH)) {
        if (!g.scanning) {
            snprintf(g.message, sizeof(g.message), "Scanning...");
            scan_start();
        }
    } else if (shell_input_button_pressed(s, PLAYOS_BUTTON_WEST)) {
        disconnect_radio();
    }

    /* Keep the cursor inside the window the last draw could actually show. */
    int vis = g.visible > 0 ? g.visible : NET_VISIBLE;
    if (g.cursor < g.top)
        g.top = g.cursor;
    if (g.cursor >= g.top + vis)
        g.top = g.cursor - vis + 1;
}

/* Signal strength → 0..4 bars. */
static int bars_for(int dbm)
{
    if (dbm >= -55) return 4;
    if (dbm >= -65) return 3;
    if (dbm >= -75) return 2;
    if (dbm >= -85) return 1;
    return 0;
}

void screen_network_draw(struct playos_shell *s, float x, float *y,
                         float label_scale, float value_scale)
{
    char line[160];

    /* One text size for the whole panel, taken from the settings screen itself
     * (value_scale is what every other tab uses for its values) so the Wi-Fi tab
     * matches the rest of Settings instead of inventing its own scale — the
     * screens had visibly different type sizes. fontSize = scale*7, so a row of
     * 12*scale leaves the text filling ~58% of it. */
    float header_scale = (float)s->output_height / 240.0f * s->dpi_scale;
    float txt = value_scale;
    float small = value_scale;
    float row_h = txt * 12.0f;

    /* Bottom of the scrolled viewport. Mirrors settings_content_bottom() in
     * screen_settings.c: the panel gets the top of the content area (as *y)
     * but not its bottom, so it has to know where to stop. */
    float content_bottom = (float)s->output_height - header_scale * 22.0f;

    /* ── Link state ────────────────────────────────────────────────── */
    const char *state_txt = g.state[0] ? g.state : "off";
    if (strcmp(state_txt, "connected") == 0 && g.ssid[0])
        snprintf(line, sizeof(line), "Connected - %s", g.ssid);
    else if (strcmp(state_txt, "connecting") == 0)
        snprintf(line, sizeof(line), "Connecting...");
    else
        snprintf(line, sizeof(line), "Not connected");

    render_draw_text("Wi-Fi", x, *y, small, 0.6f, 0.6f, 0.7f, 1.0f);
    render_draw_text(line,
                     (float)s->output_width - x -
                         render_text_width(line, txt),
                     *y, txt, 0.9f, 0.9f, 0.9f, 1.0f);
    *y += row_h;

    /* Wired LAN address, shown above the Wi-Fi one when a dock gives a lease.
     * dhcpcd manages the wired link (metric 2000, so Wi-Fi still wins the
     * default route), and the address is read from the kernel, not playos-net. */
    if (g.lan_ip[0]) {
        render_draw_text("LAN", x, *y, small, 0.6f, 0.6f, 0.7f, 1.0f);
        render_draw_text(g.lan_ip,
                         (float)s->output_width - x -
                             render_text_width(g.lan_ip, txt),
                         *y, txt, 0.9f, 0.9f, 0.9f, 1.0f);
        *y += row_h;
    }

    if (g.ip[0]) {
        render_draw_text("IP", x, *y, small, 0.6f, 0.6f, 0.7f, 1.0f);
        render_draw_text(g.ip,
                         (float)s->output_width - x -
                             render_text_width(g.ip, txt),
                         *y, txt, 0.9f, 0.9f, 0.9f, 1.0f);
        *y += row_h;
    }
    *y += txt * 2.0f;

    /* ── Passphrase entry ──────────────────────────────────────────── */
    if (g.kb_open) {
        /* Right-aligned like every other value row, so the mask can never be
         * drawn over the label — at a fixed 12*txt offset it landed *inside*
         * "PASSPHRASE" and rendered as "PAS****RASE". A trailing cursor shows
         * where typing goes, and a lone dash means nothing typed yet. */
        char masked[NET_PASS_MAX + 2];
        for (int i = 0; i < g.pass_len; i++)
            masked[i] = '*';

        if (g.pass_len == 0) {
            masked[0] = '-';
            masked[1] = '\0';
        } else {
            masked[g.pass_len] = '_';
            masked[g.pass_len + 1] = '\0';
        }

        render_draw_text("Passphrase", x, *y, small,
                         0.6f, 0.6f, 0.7f, 1.0f);
        render_draw_text(masked,
                         (float)s->output_width - x -
                             render_text_width(masked, txt),
                         *y, txt, 0.95f, 0.95f, 0.6f, 1.0f);
        *y += row_h * 1.2f;

        /* Sprint 17: the keyboard is the overlay's system OSK, not a shell
         * widget (an untrusted game cannot fake it, and one keyboard serves the
         * shell and games). This field mirrors what the OSK returns. */
        render_draw_text("Use the on-screen keyboard (touch or d-pad)",
                         x, *y, small, 0.75f, 0.75f, 0.85f, 1.0f);
        *y += row_h * 2.0f;
        render_draw_text("Done commits   B cancels", x, *y, small,
                         0.55f, 0.55f, 0.65f, 1.0f);
        *y += row_h;
        return;
    }

    /* ── Scan list ─────────────────────────────────────────────────── */
    if (g.scanning && !g.have_scanned) {
        render_draw_text("Scanning...", x, *y, txt, 0.8f, 0.8f, 0.8f, 1.0f);
        *y += row_h;
    } else if (g.count == 0) {
        render_draw_text(g.have_scanned ? "No networks found"
                                        : "Press Y to scan",
                         x, *y, txt, 0.8f, 0.8f, 0.8f, 1.0f);
        *y += row_h;
    } else {
        /* Fit the list into the space actually left. THREE rows are reserved:
         * the count line, the message line and the button hints — reserving two
         * drew the hint line below the viewport, where it was cut off mid-glyph.
         * Rows shrink (but only to 60% of the pitch) so at least four stay
         * visible. */
        float list_avail = content_bottom - *y - row_h * 3.0f;
        float rh = row_h;
        if (list_avail > 0.0f && list_avail / 4.0f < rh)
            rh = list_avail / 4.0f;
        if (rh < row_h * 0.6f)
            rh = row_h * 0.6f;

        int visible = (list_avail > 0.0f) ? (int)(list_avail / rh) : 1;
        if (visible < 1)
            visible = 1;
        if (visible > NET_MAX_AP)
            visible = NET_MAX_AP;
        g.visible = visible;

        /* One size for the panel's text, same as every other tab. */
        float rscale = txt;

        int last = g.top + visible;
        if (last > g.count)
            last = g.count;

        for (int i = g.top; i < last; i++) {
            const net_ap *ap = &g.ap[i];

            if (i == g.cursor)
                render_draw_rect(x - 6.0f, *y - 3.0f,
                                 (float)s->output_width - 2.0f * x + 12.0f,
                                 rh, 0.20f, 0.45f, 0.85f, 0.55f);

            /* Signal bars FIRST, then the SSID. Drawn to the right of the text
             * they landed on top of long names ("MESSA|RITISNIKHOUSE"). */
            int bars = bars_for(ap->dbm);
            float bar_w = rh * 0.07f;
            float bar_gap = rh * 0.10f;
            for (int b = 0; b < 4; b++) {
                float bh = (float)(b + 1) * rh * 0.13f;
                render_draw_rect(x + (float)b * bar_gap,
                                 *y + (rh * 0.58f - bh),
                                 bar_w, bh,
                                 b < bars ? 0.45f : 0.35f,
                                 b < bars ? 0.95f : 0.35f,
                                 b < bars ? 0.55f : 0.35f,
                                 b < bars ? 1.0f : 0.5f);
            }

            render_draw_text(ap->ssid, x + 5.0f * bar_gap, *y, rscale,
                             1.0f, 1.0f, 1.0f, 1.0f);

            /* Security, right-aligned. The dBm number that used to share this
             * edge overprinted it, and the bars already show the strength. */
            float sw = render_text_width(ap->security, rscale * 0.9f);
            render_draw_text(ap->security,
                             (float)s->output_width - x - sw, *y,
                             rscale * 0.9f, 0.6f, 0.8f, 1.0f, 1.0f);

            *y += rh;
        }

        if (g.count > visible) {
            int last_shown = g.top + visible;
            if (last_shown > g.count)
                last_shown = g.count;
            snprintf(line, sizeof(line), "%s%d-%d of %d%s",
                     g.top > 0 ? "^ " : "", g.top + 1, last_shown, g.count,
                     last_shown < g.count ? " v" : "");
        } else {
            snprintf(line, sizeof(line), "%d networks", g.count);
        }
        *y += txt;
        render_draw_text(line, x, *y, small, 0.55f, 0.55f, 0.65f, 1.0f);
        *y += row_h;
    }

    /* ── Message + controls ────────────────────────────────────────── */
    if (g.message[0]) {
        render_draw_text(g.message, x, *y, small,
                         0.95f, 0.85f, 0.45f, 1.0f);
        *y += row_h;
    }

    render_draw_text("A connect   Y rescan   X disconnect", x, *y,
                     small, 0.55f, 0.55f, 0.65f, 1.0f);
    *y += row_h;
}

int screen_network_keyboard_open(void)
{
    return g.kb_open;
}

/* ── View API (Sprint 28) ────────────────────────────────────────────────
 * The Media Bar Network panel drives the same logic state; these accessors
 * and actions keep the scan/status/connect/OSK behaviour in this one file. */

int
net_ap_count(void)
{
    return g.count;
}

int
net_current_saved(void)
{
    const char *ssid = net_ssid();

    if (!ssid || !ssid[0])
        return 0;
    for (int i = 0; i < g.count; i++)
        if (g.ap[i].saved && strcmp(g.ap[i].ssid, ssid) == 0)
            return 1;
    return 0;
}

/* Forget is destructive — it deletes the key, and the only way back is typing
 * it again — so it takes two presses inside a short window. */
static char   g_forget_pending[NET_SSID_MAX];
static double g_forget_deadline;

int
net_forget_pending(void)
{
    const char *ssid = net_ssid();

    if (!ssid || !ssid[0] || g_forget_pending[0] == '\0')
        return 0;
    if (now_s() > g_forget_deadline) {
        g_forget_pending[0] = '\0';
        return 0;
    }
    return strcmp(g_forget_pending, ssid) == 0;
}

void
net_forget(const char *ssid)
{
    if (!ssid || !ssid[0])
        return;

    if (!net_forget_pending()) {
        snprintf(g_forget_pending, sizeof(g_forget_pending), "%s", ssid);
        /* 10 s rather than 5: the label change is the only feedback, and a
         * lapse silently re-arms instead of forgetting (S48, on device). */
        g_forget_deadline = now_s() + 10.0;
        g.message_error = 0;
        snprintf(g.message, sizeof(g.message),
                 "Press A again to forget %.32s", ssid);
        PLAYOS_LOG_I("shell", "net: forget armed for '%.40s'", ssid);
        return;
    }
    g_forget_pending[0] = '\0';

#ifdef PLAYOS_TRUSTED_IPC
    {
        char buf[512];

        if (playos_trusted_forget_network(-1, ssid, buf, sizeof(buf)) == 0 &&
            !strstr(buf, "ForgetNetworkError")) {
            g.message_error = 0;
            snprintf(g.message, sizeof(g.message), "Forgot %.40s", ssid);
            PLAYOS_LOG_I("shell", "net: forgot '%.40s'", ssid);
            /* Drop the marker immediately: the row (and its action) disappears
             * without waiting for the next scan, which otherwise let a second
             * press fire the same forget again. */
            for (int i = 0; i < g.count; i++)
                if (strcmp(g.ap[i].ssid, ssid) == 0)
                    g.ap[i].saved = 0;
            scan_start();
        } else {
            g.message_error = 1;
            snprintf(g.message, sizeof(g.message), "Could not forget %.40s",
                     ssid);
        }
    }
#else
    g.message_error = 1;
    snprintf(g.message, sizeof(g.message), "Trusted IPC not available");
#endif
}

void
net_ap_get(int i, struct net_ap_view *out)
{
    if (!out || i < 0 || i >= g.count) {
        if (out)
            memset(out, 0, sizeof(*out));
        return;
    }

    snprintf(out->ssid, sizeof(out->ssid), "%s", g.ap[i].ssid);
    snprintf(out->security, sizeof(out->security), "%s", g.ap[i].security);
    out->dbm = g.ap[i].dbm;
    out->saved = g.ap[i].saved;
}

int
net_cursor(void)
{
    return g.cursor;
}

void
net_cursor_set(int i)
{
    if (i >= 0 && i < g.count)
        g.cursor = i;
}

int
net_scanning(void)
{
    return g.scanning;
}

int
net_have_scanned(void)
{
    return g.have_scanned;
}

const char *
net_state(void)
{
    /* A failed attempt outlives the transient "disconnected" the wpa state
     * machine reports between retries, so the column stops saying connecting. */
    if (g.attempt_failed && !g.attempt_active)
        return "failed";
    return g.state;
}

const char *
net_ssid(void)
{
    return g.ssid;
}

const char *
net_ip(void)
{
    return g.ip;
}

const char *
net_lan_ip(void)
{
    return g.lan_ip;
}

const char *
net_message(void)
{
    return g.message;
}

int
net_kb_open(void)
{
    return g.kb_open;
}

const char *
net_pass_masked(void)
{
    static char masked[NET_PASS_MAX + 2];

    for (int i = 0; i < g.pass_len && i < NET_PASS_MAX; i++)
        masked[i] = '*';

    if (g.pass_len == 0) {
        masked[0] = '-';
        masked[1] = '\0';
    } else {
        masked[g.pass_len]     = '_';
        masked[g.pass_len + 1] = '\0';
    }
    return masked;
}

void
net_tick(void)
{
    scan_poll();

    if (now_s() >= g.next_status)
        status_poll();

    if (!g.scanning && now_s() >= g.next_scan)
        scan_start();

    message_sync();
}

/* Link-only refresh for the status-bar Wi-Fi chip (S33). It must never start
 * a scan: on HOME that would keep the radio busy. */
void
net_link_tick(void)
{
    static double next;
    double now = now_s();

    if (now < next)
        return;
    next = now + 5.0;
    status_poll();
    message_sync();
}

void
net_select(int idx)
{
    if (idx < 0 || idx >= g.count)
        return;

    const net_ap *ap = &g.ap[idx];

    /* S48: a saved network reconnects with the stored key — the daemon
     * substitutes it, so no passphrase prompt. */
    if (ap->saved || strcmp(ap->security, "open") == 0)
        connect_to(ap, "");
    else
        pass_request(ap);
}

void
net_rescan(void)
{
    if (!g.scanning) {
        snprintf(g.message, sizeof(g.message), "Scanning...");
        scan_start();
    }
}

void
net_disconnect(void)
{
    disconnect_radio();
}

void
net_pass_poll(void)
{
    if (!g.osk_req)
        return;

    PlayOSTextEvent ev;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(g.pass, sizeof(g.pass), "%.*s",
                     (int)sizeof(g.pass) - 1, ev.text);
            g.pass_len = (int)strlen(g.pass);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            snprintf(g.pass, sizeof(g.pass), "%.*s",
                     (int)sizeof(g.pass) - 1, ev.text);
            g.pass_len = (int)strlen(g.pass);
            g.osk_req  = 0;
            g.kb_open  = 0;
            if (g.pass_len > 0 && g.count > 0)
                connect_to(&g.ap[g.cursor], g.pass);
            else
                snprintf(g.message, sizeof(g.message), "Empty passphrase");
        } else {
            g.osk_req = 0;
            g.kb_open = 0;
            snprintf(g.message, sizeof(g.message), "Cancelled");
        }
    }
}
