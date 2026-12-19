#ifndef NET_H
#define NET_H
/* Atualizador via GitHub Releases (WiFi do PSP + libcurl + mbedTLS) */
typedef void (*net_progress_cb)(const char *msg, float pct);

#define NET_OK        0
#define NET_NO_WIFI  -1   /* chave WLAN desligada */
#define NET_NO_AP    -2   /* nao conectou no access point */
#define NET_HTTP     -3   /* erro HTTP/TLS */
#define NET_SAVE     -4   /* erro ao gravar arquivo */
#define NET_CANCEL   -5

/* Verifica a ultima versao publicada. Retorna NET_OK e preenche remote (sha). */
int  net_latest(char *remote, int sz, net_progress_cb cb);
/* Baixa o EBOOT novo e troca o atual. dir = pasta do jogo (com / no final). */
int  net_update(const char *dir, net_progress_cb cb);
void net_shutdown(void);
const char *net_errstr(int e);
#endif
