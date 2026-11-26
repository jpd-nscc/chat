/*
 * client.c - minimal TCP chat client using select()
 *
 * Build:  gcc -Wall -o client client.c
 * Run:    ./client                  (connects to localhost:5555)
 *         ./client domain.com 5556  (connects to another machine on another port)
 *
 * Type a line and press Enter to send it. Ctrl+D to quit.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/types.h>

// override HOST and PORT from the command line
#define HOST "localhost"
#define PORT "5555"

#define BUF_SIZE 512

int connectToHost(const char *domain, const char *port_str) {
    struct addrinfo hints, *res;

    // allow IPv4 or IPv6 connections, require TCP socket
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;     // IPv4 or IPv6
    hints.ai_socktype = SOCK_STREAM; // TCP

    // create an address object for the supplied domain, and set it in res
    int status = getaddrinfo(domain, port_str, &hints, &res);
    if (status != 0) {
        fprintf(stderr, "getaddrinfo error: %s\n", gai_strerror(status));
        return -1;
    }

    int sock = -1;

    // iterate over res structure.  cast to an addrinfo struct, and try to connect
    // getaddrinfo can return multiple addresses (a domain might have both A and AAAA records,
    // or multiple IPs). Fall through to the next one if the first connect() fails, 
    // which is the correct RFC behaviour.
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);

        // if sock < 0, could not create socket, so try the next one.
        if(sock < 0) {
            continue;
        }

        // connect to the socket using the address/port provided.  
        // if it returns 0, connection was successful, and sock is the fd; get out of this loop
        if(connect(sock, p->ai_addr, p->ai_addrlen) == 0) {
            break;
        }

        // if we got this far, connection wasn't valid, so close the sock, and set sock to -1
        close(sock);
        sock = -1;
    }

    // release address info, we no longer need it
    freeaddrinfo(res);
    if(sock < 0) {
        fprintf(stderr, "Could not connect to %s:%s\n", domain, port_str);
    }

    return sock;
}

int main(int argc, char *argv[])
{
    const char *domain = (argc > 1) ? argv[1] : HOST;
    const char *port = (argc > 2) ? argv[2] : PORT;
    
    /* 1. Create a socket and connect to the server. */
    int sock = connectToHost(domain, port);
    if(sock < 0) {
        return 1;
    }

    printf("Connected to %s:%s\n", domain, port);

    /* 2. Main loop: wait for input from the keyboard OR the server. */
    while (1) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(STDIN_FILENO, &read_fds);    /* fd 0 = keyboard */
        FD_SET(sock, &read_fds);

        if (select(sock + 1, &read_fds, NULL, NULL, NULL) < 0) {
            perror("select");
            return 1;
        }

        char buf[BUF_SIZE];

        /* 3. Keyboard typed something: send it to the server. */
        if (FD_ISSET(STDIN_FILENO, &read_fds)) {
            int n = read(STDIN_FILENO, buf, sizeof(buf));
            if (n <= 0) break;              /* Ctrl+D (end of input) */
            size_t s = strlen(buf);
            write(sock, &s, sizeof(s));
            write(sock, buf, s);
        }

        /* 4. Server sent something: print it. */
        if (FD_ISSET(sock, &read_fds)) {
            size_t s;
            int s_read = read(sock, &s, sizeof(s));       // get the size of the payload
            int n = read(sock, buf, s);
            if (n <= 0) {
                printf("Server closed the connection.\n");
                break;
            }
            buf[s] = '\0';                  /* make it a proper C string */
            printf("%s", buf);
            fflush(stdout);
        }
    }

    close(sock);
    return 0;
}
