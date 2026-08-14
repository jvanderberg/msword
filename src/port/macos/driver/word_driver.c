#include "word_driver.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static int g_listen_fd = -1;
static int g_client_fd = -1;
static char g_socket_path[1024];
static char g_buffer[8192];
static size_t g_buffer_len = 0;

int WordDriverInit(void) {
    const char *path = getenv("WORD_DRIVER_SOCKET");
    struct sockaddr_un address;

    if (path == NULL || path[0] == '\0') {
        return 0;
    }
    if (strlen(path) >= sizeof(address.sun_path)) {
        fprintf(stderr, "word_driver: socket path too long\n");
        return 0;
    }

    snprintf(g_socket_path, sizeof(g_socket_path), "%s", path);
    unlink(g_socket_path);

    g_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (g_listen_fd < 0) {
        perror("word_driver: socket");
        return 0;
    }

    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    strncpy(address.sun_path, g_socket_path, sizeof(address.sun_path) - 1);

    if (bind(g_listen_fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(g_listen_fd, 1) < 0) {
        perror("word_driver: bind/listen");
        close(g_listen_fd);
        g_listen_fd = -1;
        return 0;
    }

    fcntl(g_listen_fd, F_SETFL, O_NONBLOCK);
    return 1;
}

int WordDriverActive(void) {
    return g_listen_fd >= 0 || g_client_fd >= 0;
}

/* --- minimal flat-JSON field extraction ------------------------------- */

/* Finds "name":<string|number> in json and copies the unescaped value.
 * Returns 1 on success. Only handles the flat objects this protocol uses. */
static int JsonField(const char *json, const char *name, char *out,
                     size_t out_size) {
    char pattern[80];
    const char *p;
    size_t out_len = 0;

    snprintf(pattern, sizeof(pattern), "\"%s\"", name);
    /* A key is an occurrence followed by ':'; a matching string VALUE (for
     * example the "text" in {"cmd":"text"}) is not, so keep scanning. */
    for (p = strstr(json, pattern); p != NULL;
         p = strstr(p + 1, pattern)) {
        const char *after = p + strlen(pattern);
        while (*after == ' ' || *after == '\t') after++;
        if (*after == ':') {
            p = after + 1;
            break;
        }
    }
    if (p == NULL) {
        return 0;
    }
    while (*p == ' ' || *p == '\t') p++;

    if (*p == '"') {
        p++;
        while (*p != '\0' && *p != '"' && out_len + 1 < out_size) {
            if (*p == '\\' && p[1] != '\0') {
                p++;
                switch (*p) {
                case 'n': out[out_len++] = '\n'; break;
                case 't': out[out_len++] = '\t'; break;
                case 'r': out[out_len++] = '\r'; break;
                default: out[out_len++] = *p; break;
                }
            } else {
                out[out_len++] = *p;
            }
            p++;
        }
    } else {
        while ((*p == '-' || (*p >= '0' && *p <= '9')) &&
               out_len + 1 < out_size) {
            out[out_len++] = *p++;
        }
    }
    out[out_len] = '\0';
    return 1;
}

static int JsonInt(const char *json, const char *name, int fallback) {
    char value[32];
    if (!JsonField(json, name, value, sizeof(value)) || value[0] == '\0') {
        return fallback;
    }
    return atoi(value);
}

static void ParseLine(const char *line, WordDriverEvent *event) {
    char cmd[32] = "";

    memset(event, 0, sizeof(*event));
    JsonField(line, "cmd", cmd, sizeof(cmd));

    if (strcmp(cmd, "ping") == 0) {
        event->cmd = WORD_DRIVER_PING;
    } else if (strcmp(cmd, "screenshot") == 0) {
        event->cmd = WORD_DRIVER_SCREENSHOT;
        JsonField(line, "path", event->path, sizeof(event->path));
    } else if (strcmp(cmd, "key") == 0) {
        event->cmd = WORD_DRIVER_KEY;
        JsonField(line, "key", event->key, sizeof(event->key));
        JsonField(line, "mods", event->mods, sizeof(event->mods));
        JsonField(line, "action", event->action, sizeof(event->action));
        if (event->action[0] == '\0') {
            snprintf(event->action, sizeof(event->action), "press");
        }
    } else if (strcmp(cmd, "text") == 0) {
        event->cmd = WORD_DRIVER_TEXT;
        JsonField(line, "text", event->text, sizeof(event->text));
    } else if (strcmp(cmd, "mouse") == 0) {
        event->cmd = WORD_DRIVER_MOUSE;
        event->x = JsonInt(line, "x", 0);
        event->y = JsonInt(line, "y", 0);
        JsonField(line, "action", event->action, sizeof(event->action));
        JsonField(line, "button", event->button, sizeof(event->button));
        if (event->action[0] == '\0') {
            snprintf(event->action, sizeof(event->action), "click");
        }
        if (event->button[0] == '\0') {
            snprintf(event->button, sizeof(event->button), "left");
        }
    } else if (strcmp(cmd, "state") == 0) {
        event->cmd = WORD_DRIVER_STATE;
    } else if (strcmp(cmd, "props") == 0) {
        event->cmd = WORD_DRIVER_PROPS;
        event->cp = JsonInt(line, "cp", -1);
    } else if (strcmp(cmd, "char") == 0) {
        event->cmd = WORD_DRIVER_CHAR;
        event->cp = JsonInt(line, "cp", -1);
    } else if (strcmp(cmd, "exec") == 0) {
        event->cmd = WORD_DRIVER_EXEC;
        event->bcm = JsonInt(line, "bcm", -1);
    } else if (strcmp(cmd, "repaint") == 0) {
        event->cmd = WORD_DRIVER_REPAINT;
    } else if (strcmp(cmd, "native_menu") == 0) {
        event->cmd = WORD_DRIVER_NATIVE_MENU;
        JsonField(line, "action", event->action, sizeof(event->action));
        JsonField(line, "text", event->text, sizeof(event->text));
    } else if (strcmp(cmd, "wait_idle") == 0) {
        event->cmd = WORD_DRIVER_WAIT_IDLE;
    } else if (strcmp(cmd, "quit") == 0) {
        event->cmd = WORD_DRIVER_QUIT;
    } else {
        event->cmd = WORD_DRIVER_UNKNOWN;
    }
}

int WordDriverPoll(WordDriverEvent *event) {
    char *newline;

    if (g_listen_fd < 0 && g_client_fd < 0) {
        return 0;
    }

    if (g_client_fd < 0) {
        g_client_fd = accept(g_listen_fd, NULL, NULL);
        if (g_client_fd < 0) {
            return 0;
        }
        fcntl(g_client_fd, F_SETFL, O_NONBLOCK);
    }

    /* Deliver an already-buffered complete line before reading more. */
    newline = memchr(g_buffer, '\n', g_buffer_len);
    if (newline == NULL) {
        ssize_t received = recv(g_client_fd, g_buffer + g_buffer_len,
                                sizeof(g_buffer) - g_buffer_len - 1, 0);
        if (received > 0) {
            g_buffer_len += (size_t)received;
        } else if (received == 0 ||
                   (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
            close(g_client_fd);
            g_client_fd = -1;
            g_buffer_len = 0;
            return 0;
        }
        newline = memchr(g_buffer, '\n', g_buffer_len);
    }

    if (newline == NULL) {
        return 0;
    }

    *newline = '\0';
    ParseLine(g_buffer, event);
    {
        size_t consumed = (size_t)(newline - g_buffer) + 1;
        memmove(g_buffer, g_buffer + consumed, g_buffer_len - consumed);
        g_buffer_len -= consumed;
    }
    return 1;
}

void WordDriverReply(const char *json) {
    if (g_client_fd >= 0) {
        (void)send(g_client_fd, json, strlen(json), 0);
        (void)send(g_client_fd, "\n", 1, 0);
    }
}

void WordDriverReplyOk(void) {
    WordDriverReply("{\"ok\":true}");
}

void WordDriverReplyError(const char *message) {
    char reply[1200];
    snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", message);
    WordDriverReply(reply);
}

void WordDriverShutdown(void) {
    if (g_client_fd >= 0) {
        close(g_client_fd);
        g_client_fd = -1;
    }
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
        unlink(g_socket_path);
    }
    g_buffer_len = 0;
}
