#include "html_structure.h"
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUFFER_SIZE 65536
#define PATH_SIZE 256
#define PARAM_SIZE 128

static char* load_file(const char* path) {
    if (!path) return NULL;
    FILE* f = fopen(path, "r");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* buf = (char*)malloc(sz + 1);
    if (buf && fread(buf, 1, sz, f) == sz) {
        buf[sz] = '\0';
    }
    fclose(f);
    return buf;
}

static const char* get_mime_type(const char* path) {
    const char* ext = strrchr(path, '.');
    if (!ext) return "text/plain";
    if (strcmp(ext, ".html") == 0) return "text/html";
    if (strcmp(ext, ".css") == 0) return "text/css";
    if (strcmp(ext, ".js") == 0) return "application/javascript";
    if (strcmp(ext, ".json") == 0) return "application/json";
    if (strcmp(ext, ".png") == 0) return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".svg") == 0) return "image/svg+xml";
    if (strcmp(ext, ".ico") == 0) return "image/x-icon";
    return "text/plain";
}

static void url_decode(char* s) {
    char* w = s;
    for (char* r = s; *r; r++) {
        if (*r == '%' && r[1] && r[2]) {
            *w++ = (char)strtol(r + 1, NULL, 16);
            r += 2;
        } else if (*r == '+') {
            *w++ = ' ';
        } else {
            *w++ = *r;
        }
    }
    *w = '\0';
}

static const char* extract_param(const char* query, const char* key, char* out, size_t max) {
    if (!query || !key || !out) return NULL;
    char* param = strstr(query, key);
    if (!param || param[strlen(key)] != '=') return NULL;
    strncpy(out, param + strlen(key) + 1, max - 1);
    out[max - 1] = '\0';
    url_decode(out);
    char* end = strchr(out, '&');
    if (end) *end = '\0';
    return out;
}

static HTMLNode* find_by_data_key(HTMLNode* n, const char* key) {
    if (!n || !key) return NULL;
    for (int i = 0; i < n->attr_count; i++) {
        if (strcmp(n->attributes[i].key, "data-key") == 0 && strcmp(n->attributes[i].value, key) == 0) {
            return n;
        }
    }
    for (int i = 0; i < n->child_count; i++) {
        HTMLNode* hit = find_by_data_key(n->children[i], key);
        if (hit) return hit;
    }
    return NULL;
}

static void send_response(int fd, const char* status, const char* content_type, const char* body) {
    char response[BUFFER_SIZE];
    snprintf(response, sizeof(response),
        "HTTP/1.1 %s\r\nContent-Type: %s\r\n"
        "Connection: close\r\n\r\n%s",
        status, content_type, body);
    send(fd, response, strlen(response), 0);
    close(fd);
}

static void static_file_handler(int fd, const char* filepath) {
    char full_path[PATH_SIZE];
    snprintf(full_path, sizeof(full_path), "public%s", filepath);
    char* content = load_file(full_path);
    
    if (content) {
        send_response(fd, "200 OK", get_mime_type(filepath), content);
        free(content);
    } else {
        send_response(fd, "404 Not Found", "text/plain", "");
    }
}

static HTMLNode* find_page(Server* srv, const char* route) {
    if (!srv || !route) return NULL;
    for (int i = 0; i < srv->page_count; i++) {
        if (strcmp(srv->pages[i].route, route) == 0) {
            return srv->pages[i].root;
        }
    }
    return NULL;
}

static void handle_http(int fd, Server* srv, const char* route) {
    HTMLNode* page_node = find_page(srv, route);
    char html_buf[BUFFER_SIZE];
    
    if (page_node) {
        render(page_node, html_buf, sizeof(html_buf));
    } else {
        snprintf(html_buf, sizeof(html_buf), "<h1>404</h1>");
    }
    
    send_response(fd, "200 OK", "text/html", html_buf);
}

static void fragment_handler(int fd, Server* srv, const char* route, const char* section_key) {
    HTMLNode* page_node = find_page(srv, route ? route : "/");
    char json_buf[BUFFER_SIZE];
    
    if (!page_node) {
        snprintf(json_buf, sizeof(json_buf), "{\"error\":\"route not found\"}");
        send_response(fd, "404 Not Found", "application/json", json_buf);
        return;
    }
    
    HTMLNode* target = NULL;
    if (section_key && strcmp(section_key, "perf") == 0) {
        target = build_perf_fragment();
    } else if (section_key) {
        target = find_by_data_key(page_node, section_key);
    }
    
    if (target) {
        render_json(target, json_buf, sizeof(json_buf));
        send_response(fd, "200 OK", "application/json", json_buf);
    } else {
        snprintf(json_buf, sizeof(json_buf), "{\"error\":\"section not found\"}");
        send_response(fd, "404 Not Found", "application/json", json_buf);
    }
}

void server_start(Server* s, int port) {
    if (!s) return;
    int srv_fd = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(srv_fd, SOL_SOCKET, SO_REUSEADDR, &(int){1}, sizeof(int));
    
    struct sockaddr_in addr = { .sin_family = AF_INET, .sin_addr.s_addr = INADDR_ANY, .sin_port = htons(port) };
    if (bind(srv_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind");
        return;
    }
    
    listen(srv_fd, 10);
    printf("[SERVER] http://localhost:%d\n", port);
    
    while (1) {
        struct sockaddr_in client;
        socklen_t len = sizeof(client);
        int fd = accept(srv_fd, (struct sockaddr*)&client, &len);
        if (fd < 0) continue;
        
        char peek[PATH_SIZE];
        ssize_t n = recv(fd, peek, sizeof(peek) - 1, MSG_PEEK);
        if (n <= 0) { close(fd); continue; }
        peek[n] = '\0';
        
        char path[PATH_SIZE] = "/";
        sscanf(peek, "GET %255s", path);
        char* query = strchr(path, '?');
        if (query) *query++ = '\0';
        
        if (strstr(path, "/api/fragment")) {
            char route_buf[PATH_SIZE] = "/", section_buf[PARAM_SIZE] = "";
            extract_param(query, "route=", route_buf, sizeof(route_buf));
            extract_param(query, "section=", section_buf, sizeof(section_buf));
            fragment_handler(fd, s, *route_buf ? route_buf : NULL, *section_buf ? section_buf : NULL);
        } else if (strchr(path, '.')) {
            static_file_handler(fd, path);
        } else {
            handle_http(fd, s, path);
        }
    }
}