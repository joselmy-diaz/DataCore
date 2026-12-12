#ifndef HTML_STRUCTURE_H
#define HTML_STRUCTURE_H

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>
#include "arena.h"

#define MAX_CHILDREN 50
#define MAX_ATTRIBUTES 20

typedef struct {
    const char* key;
    const char* value;
} HTMLAttr;

typedef struct HTMLNode {
    const char* tag;
    const char* content;
    HTMLAttr attributes[MAX_ATTRIBUTES];
    struct HTMLNode* children[MAX_CHILDREN];
    uint8_t attr_count;
    uint8_t child_count;
} HTMLNode;

typedef struct {
    const char* route;
    HTMLNode* root;
} HTMLPage;

typedef struct {
    HTMLPage pages[10];
    int page_count;
} Server;

HTMLNode* el(const char* tag);
HTMLNode* txt(const char* text);
void attr(HTMLNode* node, const char* key, const char* value);
HTMLNode* child(HTMLNode* parent, HTMLNode* c);
void free_tree(HTMLNode* node);
char* render(HTMLNode* root, char* buf, size_t size);
char* render_json(HTMLNode* node, char* buf, size_t size);

Server* server_create(void);
void server_register(Server* s, const char* route, HTMLNode* node);
void server_start(Server* s, int port);
void server_free(Server* s);

#endif
