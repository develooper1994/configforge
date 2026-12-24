#ifndef CONFIGFORGE_DETECT_ORDERS_H
#define CONFIGFORGE_DETECT_ORDERS_H

/* Preferences for JSON punctuation, XML, TOML-like text, other text, CBOR and
   Smile, Ion, binary property lists and Avro, in that order. Strict formats precede the
   loose ones, and NULL is an empty slot. */
#define CF_DETECT_LOOK_FORMATS 7
#define CF_DETECT_LOOK_ORDERS                                                          \
    {{"json", "json5", "toml", "xml", "yaml", "ini", NULL},                            \
     {"plist", "xml", "json", "json5", "toml", "yaml", "ini"},                         \
     {"toml", "json", "json5", "xml", "ini", "yaml", NULL},                            \
     {"json", "json5", "toml", "xml", "yaml", "ini", NULL},                            \
     {"cbor", "json", "json5", "toml", "xml", "yaml", "ini"},                          \
     {"smile", "json", "json5", "toml", "xml", "yaml", "ini"},                         \
     {"ion", "json", "json5", "toml", "xml", "yaml", "ini"},                           \
     {"bplist", "json", "json5", "toml", "xml", "yaml", "ini"},                        \
     {"avro", "json", "json5", "toml", "xml", "yaml", "ini"}}

#endif
