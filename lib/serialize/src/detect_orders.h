#ifndef CONFIGFORGE_DETECT_ORDERS_H
#define CONFIGFORGE_DETECT_ORDERS_H

#include <stddef.h>

/* The built-in formats, in the order a first look puts them. The strict
   ones come before the loose ones in each, so a strict format that reads
   the bytes is taken before a loose one is tried. A NULL is no format and
   is passed over. */
#define LOOK_FORMATS 7
static const char* const look_orders[][LOOK_FORMATS] = {
    {"json", "json5", "toml", "xml", "yaml", "ini", NULL}, /* { or [ of JSON */
    {"xml", "json", "json5", "toml", "yaml", "ini", NULL}, /* <              */
    {"toml", "json", "json5", "xml", "ini", "yaml", NULL}, /* [section], key = */
    {"json", "json5", "toml", "xml", "yaml", "ini", NULL}, /* key: or anything else */
    /* a CBOR map's head or the self-describe tag */
    {"cbor", "json", "json5", "toml", "xml", "yaml", "ini"}};

#endif
