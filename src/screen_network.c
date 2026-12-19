/**
 * screen_network.c — Wi-Fi model, actions and OSK flow (Sprint 16 T6;
 * state ownership in Sprint 71)
 *
 * Consumed by the OpenXMB Network screen (screen_network_view.c) and the HUD
 * status chip. Every action goes over the trusted control socket:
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
#include "json_util.h"
#include "playos/playos_input.h"

#ifdef PLAYOS_TRUSTED_IPC
#include "playos-runtime/trusted_control.h"
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NET_MAX_AP    32
#define NET_SSID_MAX  64
#define NET_PASS_MAX  63
#define NET_RESCAN_S  20.0      /* idle refresh */
#define NET_STATUS_S  3.0       /* link-state poll */

static int has_wireless_iface(void);

/* ── small helpers ────────────────────────────────────────────────────── */

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* Parse {"v":1,"type":"ScanResults","networks":[{...},...]}. */
static void parse_networks(struct shell_network_state *n, const char *json)
{
    int count = 0;
    char obj[512];

    for (int idx = 0; count < NET_MAX_AP; idx++) {
        char ssid[NET_SSID_MAX] = {0};
        char sec[16] = {0};
        int dbm = 0;
        int saved = 0;

        if (!json_util_get_array_object(json, "networks", idx,
                                        obj, sizeof(obj)))
            break;
        (void)json_util_get_string(obj, "ssid", ssid, sizeof(ssid));
        (void)json_util_get_string(obj, "security", sec, sizeof(sec));
        (void)json_util_get_int(obj, "signal_dbm", &dbm);
        (void)json_util_get_bool(obj, "saved", &saved);

        if (ssid[0]) {
            snprintf(n->ap[count].ssid, sizeof(n->ap[count].ssid), "%s",
                     ssid);
            snprintf(n->ap[count].security, sizeof(n->ap[count].security),
                     "%s", sec[0] ? sec : "open");
            n->ap[count].dbm = dbm;
            n->ap[count].saved = saved;
            count++;
        }
    }

    n->count = count;
    if (n->cursor >= n->count)
        n->cursor = n->count > 0 ? n->count - 1 : 0;
    if (n->view_cursor >= n->count)
        n->view_cursor = n->count > 0 ? n->count - 1 : 0;
}

/* ── requests (control.sock, via init's relay) ────────────────────────── */

static void scan_start(struct shell_network_state *n)
{
    if (n->scanning || n->scan_pid > 0)
        return;

    n->scan_buf[0] = '\0';
    n->scan_len = 0;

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
        rc = playos_trusted_scan_networks(-1, n->scan_buf, sizeof(n->scan_buf));
#endif
        size_t len = (rc >= 0) ? strlen(n->scan_buf) : 0;

        char hdr[48];
        int hl = snprintf(hdr, sizeof(hdr), "rc=%d len=%zu\n", rc, len);
        if (hl > 0) {
            ssize_t w = write(pfd[1], hdr, (size_t)hl);
            (void)w;
        }
        if (len > 0) {
            ssize_t w = write(pfd[1], n->scan_buf, len);
            (void)w;
        }

        _exit(0);
    }

    close(pfd[1]);
    n->scan_fd = pfd[0];
    fcntl(n->scan_fd, F_SETFL, O_NONBLOCK);
    n->scan_pid = pid;
    n->scanning = 1;
}

/* Non-blocking: collect the child's JSON, then reap it. */
static void scan_poll(struct shell_network_state *n)
{
    if (n->scan_pid <= 0)
        return;

    for (;;) {
        char tmp[1024];
        ssize_t got = read(n->scan_fd, tmp, sizeof(tmp));

        if (got > 0) {
            if (n->scan_len + (size_t)got < sizeof(n->scan_buf)) {
                memcpy(n->scan_buf + n->scan_len, tmp, (size_t)got);
                n->scan_len += (size_t)got;
                n->scan_buf[n->scan_len] = '\0';
            }
            continue;
        }

        if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return;                     /* still running */
        break;                          /* EOF or error */
    }

    int status = 0;
    waitpid(n->scan_pid, &status, 0);
    close(n->scan_fd);
    n->scan_fd = -1;
    n->scan_pid = -1;
    n->scanning = 0;
    n->next_scan = now_s() + NET_RESCAN_S;

    if (WIFSIGNALED(status))
        PLAYOS_LOG_W("net", "scan child killed by signal %d", WTERMSIG(status));
    else
        PLAYOS_LOG_I("net", "scan child exited with %d", WEXITSTATUS(status));

    /* Child's wire format: "rc=<int> len=<n>\n" then the JSON body. Log both
     * either way, so a failure is diagnosable from the log and not only from a
     * message on screen. */
    int ret = -1;
    size_t blen = 0;
    char *body = strchr(n->scan_buf, '\n');
    int have_hdr = (n->scan_len > 0 &&
                    sscanf(n->scan_buf, "rc=%d len=%zu", &ret, &blen) == 2);

    if (have_hdr)
        PLAYOS_LOG_I("net", "scan child: rc=%d, %zu byte body", ret, blen);
    else
        PLAYOS_LOG_W("net", "scan child: %zu bytes, no header (crashed?)",
                     n->scan_len);

    if (have_hdr && ret == 0 && body && body[1]) {
        parse_networks(n, body + 1);
        n->have_scanned = 1;
        PLAYOS_LOG_I("net", "scan: %d network(s)", n->count);
        n->message_error = 0;
        snprintf(n->message, sizeof(n->message), "%d network(s)", n->count);
    } else if (!have_hdr && n->scan_len == 0) {
        n->message_error = 1;
        snprintf(n->message, sizeof(n->message), "Scan helper died");
    } else if (!has_wireless_iface()) {
        n->message_error = 1;
        snprintf(n->message, sizeof(n->message), "No wireless interface");
    } else {
        n->message_error = 1;
        snprintf(n->message, sizeof(n->message),
                 "Scan failed (request returned %d)", ret);
    }
}

/* The wired (LAN) address is kernel state, not playos-net state: dhcpcd owns
 * that interface, so read it directly. Wi-Fi names start with "wl"; any other
 * non-loopback interface that is up with an IPv4 is the wired link. */
static void update_lan_ip(struct shell_network_state *n)
{
    struct ifaddrs *ifs = NULL;

    n->lan_ip[0] = '\0';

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
        if (inet_ntop(AF_INET, &sin->sin_addr, n->lan_ip, sizeof(n->lan_ip)))
            break;
    }

    freeifaddrs(ifs);
}

/* Fast requests: safe to run inline. */
static void
message_sync(struct shell_network_state *n)
{
    if (strcmp(n->message, n->last_message) != 0) {
        snprintf(n->last_message, sizeof(n->last_message), "%s", n->message);
        n->message_at = now_s();
    }
}

int
net_message_is_error(const struct playos_shell *s)
{
    if (!s)
        return 0;
    return s->network.message_error || s->network.attempt_failed;
}

double
net_message_age(const struct playos_shell *s)
{
    const struct shell_network_state *n;

    if (!s)
        return 1.0e9;
    n = &s->network;
    if (!n->message[0] || n->message_at <= 0.0)
        return 1.0e9;
    return now_s() - n->message_at;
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

static void attempt_fail(struct shell_network_state *n, const char *why)
{
    n->attempt_active = 0;
    n->attempt_failed = 1;
    n->message_error = 1;
    snprintf(n->message, sizeof(n->message), "Connect failed: %s", why);
    PLAYOS_LOG_W("net", "connect attempt failed: %s", why);

#ifdef PLAYOS_TRUSTED_IPC
    /* Stop wpa_supplicant from retrying a bad credential. */
    static char buf[256];
    (void)playos_trusted_disconnect_network(-1, buf, sizeof(buf));
#endif
}

static void status_poll(struct shell_network_state *n)
{
    n->next_status = now_s()
                   + (n->attempt_active ? 1.0 : NET_STATUS_S);

    update_lan_ip(n);

#ifdef PLAYOS_TRUSTED_IPC
    static char buf[1024];
    if (playos_trusted_network_status(-1, buf, sizeof(buf)) < 0)
        return;

    char st[24] = {0}, ssid[NET_SSID_MAX] = {0}, ip[64] = {0};
    (void)json_util_get_string(buf, "state", st, sizeof(st));
    (void)json_util_get_string(buf, "ssid", ssid, sizeof(ssid));
    (void)json_util_get_string(buf, "ip", ip, sizeof(ip));

    if (st[0])
        snprintf(n->state, sizeof(n->state), "%s", st);
    snprintf(n->ssid, sizeof(n->ssid), "%s", ssid);
    snprintf(n->ip, sizeof(n->ip), "%s", ip);

    if (n->attempt_active) {
        double now = now_s();

        if (strcmp(n->state, "connected") == 0) {
            n->attempt_active = 0;
            n->attempt_failed = 0;
            snprintf(n->message, sizeof(n->message), "Connected to %.40s",
                     n->ssid[0] ? n->ssid : n->attempt_ssid);
        } else if (strcmp(n->state, "failed") == 0) {
            attempt_fail(n, "authentication rejected");
        } else if (strcmp(n->state, "connecting") == 0) {
            n->attempt_got_connecting = 1;
        } else if (n->attempt_got_connecting &&
                   now - n->attempt_started > 3.0) {
            attempt_fail(n, "wrong passphrase or out of range");
        }

        if (n->attempt_active && now > n->attempt_deadline)
            attempt_fail(n, "timed out");
    }
#endif
}

/* Defined below; connect_to() falls back to it when no key is stored. */
static void pass_request(struct shell_network_state *n,
                         const struct shell_net_ap *ap);

static void connect_to(struct shell_network_state *n,
                       const struct shell_net_ap *ap, const char *psk)
{
    n->message_error = 0;
    snprintf(n->message, sizeof(n->message), "Connecting to %.40s...",
             ap->ssid);

#ifdef PLAYOS_TRUSTED_IPC
    static char buf[1024];
    int rc = playos_trusted_connect_network(-1, ap->ssid, psk, ap->security,
                                            buf, sizeof(buf));
    if (rc < 0) {
        n->message_error = 1;
        snprintf(n->message, sizeof(n->message), "Connect request failed");
        return;
    }

    if (strstr(buf, "ConnectNetworkError")) {
        char reason[48] = {0};
        (void)json_util_get_string(buf, "reason", reason, sizeof(reason));

        /* S48: the daemon has no stored key for this SSID — that is the one
         * case that should open the keyboard, and it is not an error. */
        if (strcmp(reason, "no_credentials") == 0) {
            pass_request(n, ap);
            return;
        }

        n->message_error = 1;
        snprintf(n->message, sizeof(n->message), "Failed: %s",
                 reason[0] ? reason : "unknown");
        PLAYOS_LOG_W("net", "connect '%.40s' refused: %s", ap->ssid,
                     reason[0] ? reason : "unknown");
        return;
    }

    n->attempt_active = 1;
    n->attempt_failed = 0;
    n->attempt_got_connecting = 0;
    n->attempt_started = now_s();
    n->attempt_deadline = n->attempt_started + 20.0;
    snprintf(n->attempt_ssid, sizeof(n->attempt_ssid), "%s", ap->ssid);
    n->next_status = 0.0;   /* poll the new state immediately */

    PLAYOS_LOG_I("shell", "net: connecting to '%.40s' (%s)", ap->ssid,
                 ap->security);
#endif
}

static void disconnect_radio(struct shell_network_state *n)
{
#ifdef PLAYOS_TRUSTED_IPC
    static char buf[512];
    playos_trusted_disconnect_network(-1, buf, sizeof(buf));
    n->message_error = 0;
    snprintf(n->message, sizeof(n->message), "Disconnected");
    n->attempt_active = 0;
    n->attempt_failed = 0;
    n->next_status = 0.0;
#else
    (void)n;
#endif
}

/* ── passphrase entry (Sprint 17: the system OSK) ─────────────────────── */

/* The shell no longer draws its own keyboard. It asks the compositor for the
 * system on-screen keyboard — rendered by the overlay, so an untrusted game
 * cannot present a fake one — and mirrors the text it returns into its field.
 * While the request is in flight the OSK owns the controller, so the network
 * view suspends its own list input. The target AP is copied at request time so
 * a rescan that reorders the list cannot redirect the passphrase. */
static void pass_request(struct shell_network_state *n,
                         const struct shell_net_ap *ap)
{
    PlayOSTextRequest req;

    n->pass_len = 0;
    n->pass[0]  = '\0';
    n->pass_ap  = *ap;
    n->kb_open  = 1;
    n->message_error = 0;

    req.prompt  = ap->ssid;
    req.max_len = NET_PASS_MAX;
    req.masked  = 1;

    n->osk_req = (playos_input_request_text(&req) == 0);
    if (n->osk_req) {
        snprintf(n->message, sizeof(n->message), "Passphrase for %.40s",
                 ap->ssid);
    } else {
        n->kb_open = 0;
        snprintf(n->message, sizeof(n->message),
                 "On-screen keyboard unavailable");
    }
}

/* Cancel any in-flight scan child, reset the network state and start a scan. */
void net_enter(struct playos_shell *s)
{
    struct shell_network_state *n = &s->network;

    if (n->scan_pid > 0) {
        if (n->scan_fd >= 0)
            close(n->scan_fd);
        kill(n->scan_pid, SIGTERM);
        while (waitpid(n->scan_pid, NULL, 0) < 0 && errno == EINTR)
            ;
    }
    shell_network_state_reset(n);
    snprintf(n->state, sizeof(n->state), "off");
    scan_start(n);
}

/* ── View API ──────────────────────────────────────────────────────────── */

int
net_ap_count(struct playos_shell *s)
{
    return s ? s->network.count : 0;
}

int
net_current_saved(struct playos_shell *s)
{
    const char *ssid;

    if (!s)
        return 0;
    ssid = net_ssid(s);
    if (!ssid || !ssid[0])
        return 0;
    for (int i = 0; i < s->network.count; i++)
        if (s->network.ap[i].saved && strcmp(s->network.ap[i].ssid, ssid) == 0)
            return 1;
    return 0;
}

/* Forget is destructive — it deletes the key, and the only way back is typing
 * it again — so it takes two presses inside a short window. */
int
net_forget_pending(struct playos_shell *s)
{
    struct shell_network_state *n;
    const char *ssid;

    if (!s)
        return 0;
    n = &s->network;
    ssid = net_ssid(s);
    if (!ssid || !ssid[0] || n->forget_pending[0] == '\0')
        return 0;
    if (now_s() > n->forget_deadline) {
        n->forget_pending[0] = '\0';
        return 0;
    }
    return strcmp(n->forget_pending, ssid) == 0;
}

void
net_forget(struct playos_shell *s, const char *ssid)
{
    struct shell_network_state *n;

    if (!s || !ssid || !ssid[0])
        return;
    n = &s->network;

    if (!net_forget_pending(s)) {
        snprintf(n->forget_pending, sizeof(n->forget_pending), "%s", ssid);
        /* 10 s rather than 5: the label change is the only feedback, and a
         * lapse silently re-arms instead of forgetting (S48, on device). */
        n->forget_deadline = now_s() + 10.0;
        n->message_error = 0;
        snprintf(n->message, sizeof(n->message),
                 "Press A again to forget %.32s", ssid);
        PLAYOS_LOG_I("shell", "net: forget armed for '%.40s'", ssid);
        return;
    }
    n->forget_pending[0] = '\0';

#ifdef PLAYOS_TRUSTED_IPC
    {
        char buf[512];

        if (playos_trusted_forget_network(-1, ssid, buf, sizeof(buf)) == 0 &&
            !strstr(buf, "ForgetNetworkError")) {
            n->message_error = 0;
            snprintf(n->message, sizeof(n->message), "Forgot %.40s", ssid);
            PLAYOS_LOG_I("shell", "net: forgot '%.40s'", ssid);
            /* Drop the marker immediately: the row (and its action) disappears
             * without waiting for the next scan, which otherwise let a second
             * press fire the same forget again. */
            for (int i = 0; i < n->count; i++)
                if (strcmp(n->ap[i].ssid, ssid) == 0)
                    n->ap[i].saved = 0;
            scan_start(n);
        } else {
            n->message_error = 1;
            snprintf(n->message, sizeof(n->message), "Could not forget %.40s",
                     ssid);
        }
    }
#else
    n->message_error = 1;
    snprintf(n->message, sizeof(n->message), "Trusted IPC not available");
#endif
}

void
net_ap_get(struct playos_shell *s, int i, struct net_ap_view *out)
{
    if (!out)
        return;
    if (!s || i < 0 || i >= s->network.count) {
        memset(out, 0, sizeof(*out));
        return;
    }

    snprintf(out->ssid, sizeof(out->ssid), "%s", s->network.ap[i].ssid);
    snprintf(out->security, sizeof(out->security), "%s",
             s->network.ap[i].security);
    out->dbm = s->network.ap[i].dbm;
    out->saved = s->network.ap[i].saved;
}

int
net_scanning(struct playos_shell *s)
{
    return s ? s->network.scanning : 0;
}

int
net_have_scanned(struct playos_shell *s)
{
    return s ? s->network.have_scanned : 0;
}

const char *
net_state(struct playos_shell *s)
{
    const struct shell_network_state *n;

    if (!s)
        return "";
    n = &s->network;
    /* A failed attempt outlives the transient "disconnected" the wpa state
     * machine reports between retries, so the column stops saying connecting. */
    if (n->attempt_failed && !n->attempt_active)
        return "failed";
    return n->state;
}

const char *
net_ssid(struct playos_shell *s)
{
    return s ? s->network.ssid : "";
}

const char *
net_ip(struct playos_shell *s)
{
    return s ? s->network.ip : "";
}

const char *
net_lan_ip(struct playos_shell *s)
{
    return s ? s->network.lan_ip : "";
}

const char *
net_message(struct playos_shell *s)
{
    return s ? s->network.message : "";
}

int
net_kb_open(struct playos_shell *s)
{
    return s ? s->network.kb_open : 0;
}

const char *
net_pass_masked(struct playos_shell *s)
{
    static char masked[NET_PASS_MAX + 2];
    const struct shell_network_state *n;

    if (!s)
        return "";
    n = &s->network;
    for (int i = 0; i < n->pass_len && i < NET_PASS_MAX; i++)
        masked[i] = '*';

    if (n->pass_len == 0) {
        masked[0] = '-';
        masked[1] = '\0';
    } else {
        masked[n->pass_len]     = '_';
        masked[n->pass_len + 1] = '\0';
    }
    return masked;
}

void
net_tick(struct playos_shell *s)
{
    struct shell_network_state *n;

    if (!s)
        return;
    n = &s->network;
    scan_poll(n);

    if (now_s() >= n->next_status)
        status_poll(n);

    if (!n->scanning && now_s() >= n->next_scan)
        scan_start(n);

    message_sync(n);
}

/* Link-only refresh for the status-bar Wi-Fi chip (S33). It must never start
 * a scan: on HOME that would keep the radio busy. */
void
net_link_tick(struct playos_shell *s)
{
    struct shell_network_state *n;
    double now;

    if (!s)
        return;
    n = &s->network;
    now = now_s();

    if (now < n->link_next)
        return;
    n->link_next = now + 5.0;
    status_poll(n);
    message_sync(n);
}

void
net_select(struct playos_shell *s, int idx)
{
    struct shell_network_state *n;
    const struct shell_net_ap *ap;

    if (!s || idx < 0 || idx >= s->network.count)
        return;
    n = &s->network;
    ap = &n->ap[idx];
    n->cursor = idx;

    /* S48: a saved network reconnects with the stored key — the daemon
     * substitutes it, so no passphrase prompt. */
    if (ap->saved || strcmp(ap->security, "open") == 0)
        connect_to(n, ap, "");
    else
        pass_request(n, ap);
}

void
net_rescan(struct playos_shell *s)
{
    struct shell_network_state *n;

    if (!s)
        return;
    n = &s->network;
    if (!n->scanning) {
        snprintf(n->message, sizeof(n->message), "Scanning...");
        scan_start(n);
    }
}

void
net_disconnect(struct playos_shell *s)
{
    if (s)
        disconnect_radio(&s->network);
}

void
net_pass_poll(struct playos_shell *s)
{
    struct shell_network_state *n;
    PlayOSTextEvent ev;

    if (!s)
        return;
    n = &s->network;
    if (!n->osk_req)
        return;

    while (playos_input_poll_text(&ev)) {
        if (ev.type == PLAYOS_TEXT_EVENT_CHANGED) {
            snprintf(n->pass, sizeof(n->pass), "%.*s",
                     (int)sizeof(n->pass) - 1, ev.text);
            n->pass_len = (int)strlen(n->pass);
        } else if (ev.type == PLAYOS_TEXT_EVENT_COMMITTED) {
            snprintf(n->pass, sizeof(n->pass), "%.*s",
                     (int)sizeof(n->pass) - 1, ev.text);
            n->pass_len = (int)strlen(n->pass);
            n->osk_req  = 0;
            n->kb_open  = 0;
            if (n->pass_len > 0 && n->pass_ap.ssid[0])
                connect_to(n, &n->pass_ap, n->pass);
            else
                snprintf(n->message, sizeof(n->message), "Empty passphrase");
        } else {
            n->osk_req = 0;
            n->kb_open = 0;
            snprintf(n->message, sizeof(n->message), "Cancelled");
        }
    }
}
