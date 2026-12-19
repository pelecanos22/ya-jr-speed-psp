#include <pspkernel.h>
#include <pspctrl.h>
#include <psputility.h>
#include <pspnet.h>
#include <pspnet_inet.h>
#include <pspnet_apctl.h>
#include <pspnet_resolver.h>
#include <pspwlan.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <curl/curl.h>
#include "net.h"

#ifndef GH_REPO
#define GH_REPO "USUARIO/REPOSITORIO"
#endif
#define BASE "https://github.com/" GH_REPO "/releases/download/psp-latest/"

static int g_up = 0, g_curl = 0;
static net_progress_cb g_cb;

static int cancelled(void) {
    SceCtrlData pad;
    sceCtrlPeekBufferPositive(&pad, 1);
    return (pad.Buttons & PSP_CTRL_CIRCLE) != 0;
}

const char *net_errstr(int e) {
    switch (e) {
    case NET_OK: return "OK";
    case NET_NO_WIFI: return "Ligue a chave WLAN do PSP";
    case NET_NO_AP: return "Sem conexao: configure o WiFi no XMB (Perfil 1)";
    case NET_HTTP: return "Falha ao falar com o GitHub";
    case NET_SAVE: return "Falha ao gravar no Memory Stick";
    case NET_CANCEL: return "Cancelado";
    }
    return "Erro";
}

static int wifi_up(void) {
    if (g_up) return NET_OK;
    if (!sceWlanGetSwitchState()) return NET_NO_WIFI;
    if (g_cb) g_cb("Iniciando rede...", 0);
    sceUtilityLoadNetModule(PSP_NET_MODULE_COMMON);
    sceUtilityLoadNetModule(PSP_NET_MODULE_INET);
    if (sceNetInit(128 * 1024, 42, 4 * 1024, 42, 4 * 1024) < 0) return NET_NO_AP;
    sceNetInetInit();
    sceNetApctlInit(0x8000, 48);
    sceNetResolverInit();
    for (int prof = 1; prof <= 3; prof++) {
        char m[64];
        snprintf(m, sizeof m, "Conectando WiFi (perfil %d)... O = cancelar", prof);
        if (g_cb) g_cb(m, 0);
        if (sceNetApctlConnect(prof) != 0) continue;
        for (int t = 0; t < 120; t++) { /* ate 12 s */
            int st = 0;
            sceNetApctlGetState(&st);
            if (st == PSP_NET_APCTL_STATE_GOT_IP) { g_up = 1; return NET_OK; }
            if (cancelled()) { sceNetApctlDisconnect(); return NET_CANCEL; }
            sceKernelDelayThread(100 * 1000);
        }
        sceNetApctlDisconnect();
    }
    return NET_NO_AP;
}

void net_shutdown(void) {
    if (g_curl) { curl_global_cleanup(); g_curl = 0; }
    if (g_up) {
        sceNetApctlDisconnect();
        sceNetApctlTerm();
        sceNetResolverTerm();
        sceNetInetTerm();
        sceNetTerm();
        sceUtilityUnloadNetModule(PSP_NET_MODULE_INET);
        sceUtilityUnloadNetModule(PSP_NET_MODULE_COMMON);
        g_up = 0;
    }
}

typedef struct { char *buf; int sz, len; SceUID fd; } Sink;

static size_t wr(void *p, size_t s, size_t n, void *u) {
    Sink *k = (Sink *)u; size_t b = s * n;
    if (k->fd >= 0) {
        if (sceIoWrite(k->fd, p, b) != (int)b) return 0;
        k->len += b;
    } else if (k->buf) {
        if (k->len + (int)b >= k->sz) b = k->sz - 1 - k->len;
        memcpy(k->buf + k->len, p, b); k->len += b; k->buf[k->len] = 0;
    }
    return s * n;
}

static int prog(void *u, curl_off_t dt, curl_off_t dn, curl_off_t ut, curl_off_t un) {
    (void)u; (void)ut; (void)un;
    if (cancelled()) return 1;
    if (g_cb && dt > 0) g_cb("Baixando atualizacao...", (float)dn / (float)dt);
    return 0;
}

static int get(const char *url, Sink *k) {
    if (!g_curl) { curl_global_init(CURL_GLOBAL_DEFAULT); g_curl = 1; }
    CURL *c = curl_easy_init();
    if (!c) return NET_HTTP;
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 6L);
    /* o PSP nao tem relogio/CA confiavel: sem verificacao de certificado */
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "YAJR-PSP-Updater");
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 180L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, k);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, prog);
    CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    if (rc == CURLE_ABORTED_BY_CALLBACK) return NET_CANCEL;
    return rc == CURLE_OK ? NET_OK : NET_HTTP;
}

int net_latest(char *remote, int sz, net_progress_cb cb) {
    g_cb = cb;
    int r = wifi_up();
    if (r) return r;
    if (cb) cb("Procurando atualizacao...", 0);
    Sink k = { remote, sz, 0, -1 };
    remote[0] = 0;
    r = get(BASE "version.txt", &k);
    if (r) return r;
    for (int i = 0; remote[i]; i++) if (remote[i] == '\n' || remote[i] == '\r' || remote[i] == ' ') { remote[i] = 0; break; }
    return remote[0] ? NET_OK : NET_HTTP;
}

int net_update(const char *dir, net_progress_cb cb) {
    char path[256], tmp[256], bak[256];
    g_cb = cb;
    int r = wifi_up();
    if (r) return r;
    snprintf(path, sizeof path, "%sEBOOT.PBP", dir);
    snprintf(tmp, sizeof tmp, "%sEBOOT.NEW", dir);
    snprintf(bak, sizeof bak, "%sEBOOT.OLD", dir);
    SceUID fd = sceIoOpen(tmp, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) return NET_SAVE;
    Sink k = { NULL, 0, 0, fd };
    r = get(BASE "EBOOT.PBP", &k);
    sceIoClose(fd);
    if (r) { sceIoRemove(tmp); return r; }
    /* valida: tem que ser um PBP de verdade (\0PBP) e ter tamanho razoavel */
    char hd[4] = {0};
    fd = sceIoOpen(tmp, PSP_O_RDONLY, 0);
    if (fd >= 0) { sceIoRead(fd, hd, 4); sceIoClose(fd); }
    if (k.len < 100 * 1024 || memcmp(hd, "\0PBP", 4) != 0) { sceIoRemove(tmp); return NET_HTTP; }
    /* troca segura: EBOOT.PBP -> EBOOT.OLD, EBOOT.NEW -> EBOOT.PBP */
    sceIoRemove(bak);
    sceIoRename(path, bak);
    if (sceIoRename(tmp, path) < 0) {
        sceIoRename(bak, path); /* desfaz */
        sceIoRemove(tmp);
        return NET_SAVE;
    }
    sceIoRemove(bak);
    return NET_OK;
}
