/* Hand-written single-threaded HTTP/1.1 server. The language owns routing. */
#define _POSIX_C_SOURCE 200809L

#include "cinder.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define MAX_HEADER_BYTES (64u * 1024u)
#define MAX_BODY_BYTES (4u * 1024u * 1024u)

typedef struct {
    char *status;
    char *content_type;
    char *body;
    size_t body_len;
    char *header_name;
    char *header_value;
} HttpResponse;

static bool send_all(int fd, const char *data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        ssize_t written = send(fd, data + sent, len - sent, 0);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        sent += (size_t)written;
    }
    return true;
}

static void send_simple(int fd, const char *status, const char *body) {
    Buf head;
    buf_init(&head);
    buf_append_cstr(&head, "HTTP/1.1 ");
    buf_append_cstr(&head, status);
    buf_append_cstr(&head,
                    "\r\nContent-Type: text/plain; charset=utf-8\r\n");
    char length[64];
    snprintf(length, sizeof length, "Content-Length: %zu\r\n",
             strlen(body));
    buf_append_cstr(&head, length);
    buf_append_cstr(&head,
                    "Connection: close\r\nCache-Control: no-store\r\n\r\n");
    send_all(fd, head.data, head.len);
    send_all(fd, body, strlen(body));
    buf_free(&head);
}

static bool find_double_crlf(const char *data, size_t len, size_t *position) {
    for (size_t index = 0; index + 4 <= len; index++) {
        if (data[index] == '\r' && data[index + 1] == '\n' &&
            data[index + 2] == '\r' && data[index + 3] == '\n') {
            *position = index;
            return true;
        }
    }
    return false;
}

static bool field_text(Value value, Buf *out) {
    switch (value.kind) {
    case V_STR:
        buf_append(out, value.as.str->data, value.as.str->len);
        return true;
    case V_SYM:
        buf_append(out, value.as.sym->name, value.as.sym->len);
        return true;
    case V_INT:
    case V_FLOAT: {
        char *text = value_to_string(value, false);
        buf_append_cstr(out, text);
        free(text);
        return true;
    }
    case V_NIL:
        return true;
    default:
        return false;
    }
}

static bool value_nth(Value list, int index, Value *out) {
    Value cursor = list;
    int current = 0;
    while (cursor.kind == V_CONS) {
        if (current == index) {
            *out = cursor.as.cons->car;
            return true;
        }
        cursor = cursor.as.cons->cdr;
        current++;
    }
    return false;
}

static void response_error(HttpResponse *response, const char *message) {
    response->status = xstrndup("500 Internal Server Error", 25);
    response->content_type =
        xstrndup("text/plain; charset=utf-8", 25);
    Buf body;
    buf_init(&body);
    buf_append_cstr(&body, "backend error: ");
    buf_append_cstr(&body, message);
    buf_append_char(&body, '\n');
    response->body = buf_take(&body);
    response->body_len = strlen(response->body);
    response->header_name = NULL;
    response->header_value = NULL;
}

static void backend_handle(const char *method, const char *path,
                           const char *body, size_t body_len,
                           HttpResponse *response) {
    Interp *interp = interp_new();
    CError error;
    cerror_clear(&error);
    interp_load(interp, CINDER_API_SOURCE, strlen(CINDER_API_SOURCE),
                &DIALECT_CINDER, &error);
    if (error.failed) {
        char *message = cerror_format(&error);
        response_error(response, message);
        free(message);
        return;
    }

    Value arguments[3] = {
        value_str(str_from_cstr(method)),
        value_str(str_from_cstr(path)),
        value_str(str_new(body, body_len)),
    };
    Value result;
    if (!interp_invoke(interp, "טפל", arguments, 3, &result, &error)) {
        char *message = cerror_format(&error);
        response_error(response, message);
        free(message);
        return;
    }

    Value fields[5];
    for (int index = 0; index < 5; index++) {
        if (!value_nth(result, index, &fields[index])) {
            response_error(response, "bad response from backend program");
            return;
        }
    }
    Buf buffers[5];
    for (int index = 0; index < 5; index++) {
        buf_init(&buffers[index]);
        if (!field_text(fields[index], &buffers[index])) {
            for (int cleanup = 0; cleanup < 5; cleanup++) {
                buf_free(&buffers[cleanup]);
            }
            response_error(response, "bad response from backend program");
            return;
        }
    }

    response->status = buf_take(&buffers[0]);
    response->content_type = buf_take(&buffers[1]);
    response->body_len = buffers[2].len;
    response->body = buf_take(&buffers[2]);
    char *header_name = buf_take(&buffers[3]);
    char *header_value = buf_take(&buffers[4]);
    if (header_name[0] == '\0') {
        free(header_name);
        free(header_value);
        response->header_name = NULL;
        response->header_value = NULL;
    } else {
        response->header_name = header_name;
        response->header_value = header_value;
    }
}

static void free_response(HttpResponse *response) {
    free(response->status);
    free(response->content_type);
    free(response->body);
    free(response->header_name);
    free(response->header_value);
}

static void send_response(int fd, const HttpResponse *response) {
    Buf head;
    buf_init(&head);
    buf_append_cstr(&head, "HTTP/1.1 ");
    buf_append_cstr(&head, response->status);
    buf_append_cstr(&head, "\r\nContent-Type: ");
    buf_append_cstr(&head, response->content_type);
    buf_append_cstr(&head, "\r\n");
    if (response->header_name) {
        buf_append_cstr(&head, response->header_name);
        buf_append_cstr(&head, ": ");
        buf_append_cstr(&head, response->header_value);
        buf_append_cstr(&head, "\r\n");
    }
    char length[64];
    snprintf(length, sizeof length, "Content-Length: %zu\r\n",
             response->body_len);
    buf_append_cstr(&head, length);
    buf_append_cstr(&head,
                    "Connection: close\r\nCache-Control: no-store\r\n\r\n");
    send_all(fd, head.data, head.len);
    if (response->body_len) {
        send_all(fd, response->body, response->body_len);
    }
    buf_free(&head);
}

static void handle_client(int fd) {
    struct timeval timeout;
    timeout.tv_sec = 15;
    timeout.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);

    Buf request;
    buf_init(&request);
    size_t header_end = 0;
    bool found = false;
    for (;;) {
        if (find_double_crlf(request.data ? request.data : "", request.len,
                             &header_end)) {
            found = true;
            break;
        }
        if (request.len > MAX_HEADER_BYTES) {
            send_simple(fd, "431 Request Header Fields Too Large",
                        "request headers too large\n");
            buf_free(&request);
            return;
        }
        char chunk[4096];
        ssize_t read = recv(fd, chunk, sizeof chunk, 0);
        if (read == 0) {
            send_simple(fd, "400 Bad Request", "incomplete request\n");
            buf_free(&request);
            return;
        }
        if (read < 0) {
            if (errno == EINTR) {
                continue;
            }
            buf_free(&request);
            return;
        }
        buf_append(&request, chunk, (size_t)read);
    }
    if (!found) {
        send_simple(fd, "400 Bad Request", "incomplete request\n");
        buf_free(&request);
        return;
    }

    char *head = xstrndup(request.data, header_end);
    char *request_line = head;
    char *line_end = strstr(request_line, "\r\n");
    if (!line_end) {
        free(head);
        buf_free(&request);
        send_simple(fd, "400 Bad Request", "malformed request line\n");
        return;
    }
    *line_end = '\0';
    char *rest = line_end + 2;

    char *method = request_line;
    char *target = strchr(method, ' ');
    char *version = NULL;
    if (target) {
        *target++ = '\0';
        version = strchr(target, ' ');
        if (version) {
            *version++ = '\0';
        }
    }
    if (!target || !version || method[0] == '\0' || target[0] == '\0' ||
        strncmp(version, "HTTP/", 5) != 0) {
        free(head);
        buf_free(&request);
        send_simple(fd, "400 Bad Request", "malformed request line\n");
        return;
    }
    while (*version == ' ' || *version == '\t') {
        version++;
    }

    long content_length = -1;
    bool bad_length = false;
    while (rest && *rest) {
        char *next = strstr(rest, "\r\n");
        if (next) {
            *next = '\0';
            next += 2;
        }
        char *colon = strchr(rest, ':');
        if (colon) {
            *colon = '\0';
            char *name = rest;
            char *value = colon + 1;
            while (*name == ' ' || *name == '\t') {
                name++;
            }
            char *name_end = name + strlen(name);
            while (name_end > name &&
                   (name_end[-1] == ' ' || name_end[-1] == '\t')) {
                *--name_end = '\0';
            }
            while (*value == ' ' || *value == '\t') {
                value++;
            }
            char *value_end = value + strlen(value);
            while (value_end > value &&
                   (value_end[-1] == ' ' || value_end[-1] == '\t')) {
                *--value_end = '\0';
            }
            if (strcasecmp(name, "content-length") == 0) {
                char *end = NULL;
                errno = 0;
                long parsed = strtol(value, &end, 10);
                if (!end || *end != '\0' || end == value || parsed < 0 ||
                    errno == ERANGE) {
                    bad_length = true;
                } else {
                    content_length = parsed;
                }
            }
        }
        rest = next;
    }
    if (bad_length) {
        free(head);
        buf_free(&request);
        send_simple(fd, "400 Bad Request", "bad Content-Length\n");
        return;
    }
    if (content_length < 0) {
        content_length = 0;
    }
    if ((unsigned long)content_length > MAX_BODY_BYTES) {
        free(head);
        buf_free(&request);
        send_simple(fd, "413 Payload Too Large", "request body too large\n");
        return;
    }

    size_t body_start = header_end + 4;
    while (request.len < body_start + (size_t)content_length) {
        char chunk[4096];
        ssize_t read = recv(fd, chunk, sizeof chunk, 0);
        if (read == 0) {
            free(head);
            buf_free(&request);
            send_simple(fd, "400 Bad Request", "incomplete request body\n");
            return;
        }
        if (read < 0) {
            if (errno == EINTR) {
                continue;
            }
            free(head);
            buf_free(&request);
            return;
        }
        buf_append(&request, chunk, (size_t)read);
    }

    char *path = target;
    char *query = strchr(path, '?');
    if (query) {
        *query = '\0';
    }

    HttpResponse response;
    memset(&response, 0, sizeof response);
    backend_handle(method, path, request.data + body_start,
                   (size_t)content_length, &response);
    send_response(fd, &response);
    free_response(&response);
    free(head);
    buf_free(&request);
}

int http_serve(int port) {
    signal(SIGPIPE, SIG_IGN);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) {
        fprintf(stderr, "Cinder error: cannot create socket: %s\n",
                strerror(errno));
        return 1;
    }
    int reuse = 1;
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof reuse);
    struct sockaddr_in address;
    memset(&address, 0, sizeof address);
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(0x7f000001u);
    address.sin_port = htons((uint16_t)port);
    if (bind(listener, (struct sockaddr *)&address, sizeof address) < 0) {
        fprintf(stderr, "Cinder error: cannot bind 127.0.0.1:%d: %s\n", port,
                strerror(errno));
        close(listener);
        return 1;
    }
    if (listen(listener, 16) < 0) {
        fprintf(stderr, "Cinder error: cannot listen on 127.0.0.1:%d: %s\n",
                port, strerror(errno));
        close(listener);
        return 1;
    }
    printf("Cinder C runtime listening on http://127.0.0.1:%d/\n", port);
    fflush(stdout);
    for (;;) {
        int client = accept(listener, NULL, NULL);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            fprintf(stderr, "Cinder error: accept failed: %s\n",
                    strerror(errno));
            continue;
        }
        handle_client(client);
        close(client);
    }
    return 0;
}
