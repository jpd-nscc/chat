/*
 * server.c - minimal TCP chat server using select(), with colored names
 *
 * Send "/color RED" (or GREEN, BLUE, ...) to change your text color.
 * Send "/color NONE" to go back to the default.
 *
 * Build:  gcc -Wall -o server server.c
 * Run:    ./server            (listens on port 5555)
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>     /* strcasecmp() */
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/select.h>

#ifndef PORT
  #define PORT        5555
#endif

#ifndef MAX_CLIENTS
  #define MAX_CLIENTS 10
#endif

#ifndef BUF_SIZE
  #define BUF_SIZE    512
#endif

#define ANSI_RESET  "\033[0m"   /* switches the terminal back to normal text */

struct client {
    int  fd;            /* -1 means this slot is empty */
    char name[32];
    char color[16];     /* ANSI code like "\033[31m", or "" for no color */
};

struct client clients[MAX_CLIENTS];

/* Color names a user can pick, and the ANSI escape code for each. */
struct color {
    const char *name;
    const char *code;
};

struct color colors[] = {
    { "RED",     "\033[31m" },
    { "GREEN",   "\033[32m" },
    { "YELLOW",  "\033[33m" },
    { "BLUE",    "\033[34m" },
    { "MAGENTA", "\033[35m" },
    { "CYAN",    "\033[36m" },
    { "WHITE",   "\033[37m" },
    { "NONE",    ""          },
};
#define NUM_COLORS (sizeof(colors) / sizeof(colors[0]))

/* Look up a color by name (case doesn't matter). Returns NULL if not found. */
const char *find_color(const char *name)
{
    for (int i = 0; i < (int)NUM_COLORS; i++) {
        if (strcasecmp(colors[i].name, name) == 0) return colors[i].code;
    }
    return NULL;
}

void _write(int fd, const char *msg, int len) {
  size_t s = htonl(strlen(msg));
  write(fd, &s, sizeof(s));
  write(fd, msg, s);
}

/* Send msg to every connected client except the one with fd 'skip'. */
void broadcast(const char *msg, int skip)
{
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd != -1 && clients[i].fd != skip) {
            _write(clients[i].fd, msg, strlen(msg));
        }
    }

    printf("%s", msg);      /* echo to the server console too */
}

int main(void)
{
    /* 1. Create the listening socket. */
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);

    int yes = 1;    /* lets us restart the server right away on the same port */
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(PORT);    // host to network short
    addr.sin_addr.s_addr = INADDR_ANY;

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return 1;
    }
    listen(listen_fd, 5);
    printf("Chat server listening on port %d\n", PORT);

    /* 2. Mark every client slot as empty. */
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
    }

    /* 3. Main loop: wait for activity on any socket. */
    while (1) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(listen_fd, &read_fds);
        int max_fd = listen_fd;

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i].fd != -1) {
                FD_SET(clients[i].fd, &read_fds);
                if (clients[i].fd > max_fd) max_fd = clients[i].fd;
            }
        }

        /* Blocks until at least one socket has something to read. */
        if (select(max_fd + 1, &read_fds, NULL, NULL, NULL) < 0) {
            perror("select");
            return 1;
        }

        /* 4. New connection? */
        if (FD_ISSET(listen_fd, &read_fds)) {
            int new_fd = accept(listen_fd, NULL, NULL);

            int slot = -1;
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i].fd == -1) { slot = i; break; }
            }

            if (slot == -1) {
                char *full = "Server full, try later.\n";
                _write(new_fd, full, strlen(full));
                close(new_fd);
            } else {
                clients[slot].fd = new_fd;
                clients[slot].color[0] = '\0';     /* default: no color */
                snprintf(clients[slot].name, sizeof(clients[slot].name), "user%d", slot + 1);

                char msg[64];
                snprintf(msg, sizeof(msg), "* %s joined\n", clients[slot].name);
                broadcast(msg, new_fd);
            }
        }

        /* 5. Data (or a disconnect) from an existing client? */
        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = clients[i].fd;
            if (fd == -1 || !FD_ISSET(fd, &read_fds)) continue;

            char buf[BUF_SIZE];
            
            size_t s;
            int size_n = read(fd, &s, sizeof(s));
            s = ntohl(s);
            int n = read(fd, buf, s);

            if (n <= 0) {
                /* 0 = client closed the connection, <0 = error. Either way, drop it. */
                char msg[64];
                snprintf(msg, sizeof(msg), "* %s left\n", clients[i].name);
                close(fd);
                clients[i].fd = -1;
                broadcast(msg, -1);
                continue;
            }

            buf[n] = '\0';                      /* make it a proper C string */
            buf[strcspn(buf, "\r\n")] = '\0';    /* chop off the newline */

            /* Is this a "/color NAME" command? */
            if (strncmp(buf, "/color ", 7) == 0) {
                const char *code = find_color(buf + 7);
                if (code == NULL) {
                    char *err = "Unknown color. Try RED, GREEN, YELLOW, BLUE, MAGENTA, CYAN, WHITE or NONE.\n";
                    write(fd, err, strlen(err));
                    continue;
                }
                snprintf(clients[i].color, sizeof(clients[i].color), "%s", code);

                char msg[128];
                snprintf(msg, sizeof(msg), "%s* %s changed color to %s%s\n",
                         clients[i].color, clients[i].name, buf + 7, ANSI_RESET);
                broadcast(msg, -1);
                continue;
            }

            /* Is this a "/name NAME" command? */
            if (strncmp(buf, "/name ", 6) == 0) {
                char *name = buf + 6;
                name[31] = '\0';

                char msg[128];
                snprintf(msg, sizeof(msg), "%s changed name to %s\n", clients[i].name, name);
                broadcast(msg, -1);

                strncpy(clients[i].name, name, 31);
                continue;
            }

            /* Normal message: switch to the user's color, print, switch back. */
            char msg[BUF_SIZE + 64];
            snprintf(msg, sizeof(msg), "%s%s: %s%s\n",
                     clients[i].color, clients[i].name, buf, ANSI_RESET);
            broadcast(msg, fd);
        }
    }
}
