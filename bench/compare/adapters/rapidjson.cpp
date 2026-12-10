// RapidJSON: Document::Parse over the bytes and their length. The headline row
// `rapidjson` uses kParseValidateEncodingFlag in strict mode (ConfigForge
// refuses invalid UTF-8, D-108) and the default flags in loose mode;
// `rapidjson-nocheck` always uses the default flags, which do not check the
// encoding.
#include "touch.h"

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

namespace {

using namespace rapidjson;

void walk(const Value& v, Touch& t) {
    if (v.IsObject()) {
        ++t.containers;
        for (auto m = v.MemberBegin(); m != v.MemberEnd(); ++m) {
            touch_string(t, m->name.GetStringLength());
            walk(m->value, t);
        }
    } else if (v.IsArray()) {
        ++t.containers;
        for (auto e = v.Begin(); e != v.End(); ++e)
            walk(*e, t);
    } else if (v.IsString()) {
        touch_string(t, v.GetStringLength());
    } else if (v.IsNumber()) {
        if (v.IsDouble())
            touch_real(t, v.GetDouble());
        else if (v.IsUint64() && !v.IsInt64())
            touch_int(t, (int64_t)v.GetUint64());
        else
            touch_int(t, v.GetInt64());
    } else if (v.IsBool()) {
        ++t.bools;
    } else if (v.IsNull()) {
        ++t.nulls;
    }
}

template <unsigned Flags> bool run(const char* p, size_t n, Touch& t) {
    Document d;
    d.Parse<Flags>(p, n);
    if (d.HasParseError())
        return false;
    // the root container is not counted
    if (d.IsObject()) {
        for (auto m = d.MemberBegin(); m != d.MemberEnd(); ++m) {
            touch_string(t, m->name.GetStringLength());
            walk(m->value, t);
        }
    } else if (d.IsArray()) {
        for (auto e = d.Begin(); e != d.End(); ++e)
            walk(*e, t);
    } else {
        walk(d, t);
    }
    return true;
}

bool parse(const char* p, size_t n, bool strict, Touch& t) {
    return strict ? run<kParseValidateEncodingFlag>(p, n, t)
                  : run<kParseDefaultFlags>(p, n, t);
}

bool parse_nocheck(const char* p, size_t n, bool, Touch& t) {
    return run<kParseDefaultFlags>(p, n, t);
}

const Value* find_leaf(const Value* v, std::string_view path) {
    for (;;) {
        const auto dot  = path.find('.');
        const auto part = path.substr(0, dot);
        if (part.empty())
            return nullptr;
        if (v->IsObject()) {
            if (part.size() > std::numeric_limits<SizeType>::max())
                return nullptr;
            const Value key(StringRef(part.data(), static_cast<SizeType>(part.size())));
            auto        it = v->FindMember(key);
            if (it == v->MemberEnd())
                return nullptr;
            v = &it->value;
        } else if (v->IsArray()) {
            size_t index;
            if (!cfb_lookup_index(part, index) || index >= v->Size())
                return nullptr;
            v = &(*v)[static_cast<SizeType>(index)];
        } else {
            return nullptr;
        }
        if (dot == std::string_view::npos)
            return v;
        path.remove_prefix(dot + 1);
    }
}

bool matches(const Value& v, ScalarKind k) {
    switch (k) {
    case SK_STR:
        return v.IsString();
    case SK_NULL:
        return v.IsNull();
    case SK_BOOL:
        return v.IsBool();
    case SK_INT:
        return v.IsInt64() || v.IsUint64();
    case SK_REAL:
        return v.IsDouble();
    }
    return false;
}

template <unsigned Flags>
size_t lookup_run(const char* p, size_t n, const LookupKey* keys, size_t nkeys,
                  Touch& t) {
    Document d;
    d.Parse<Flags>(p, n);
    if (d.HasParseError())
        return SIZE_MAX;
    size_t found = 0;
    for (size_t i = 0; i < nkeys; ++i) {
        if (const auto* v = find_leaf(&d, keys[i].path);
            v && matches(*v, keys[i].kind)) {
            walk(*v, t);
            ++found;
        }
    }
    return found;
}

size_t lookup(const char* p, size_t n, bool strict, const LookupKey* keys, size_t nkeys,
              Touch& t) {
    return strict ? lookup_run<kParseValidateEncodingFlag>(p, n, keys, nkeys, t)
                  : lookup_run<kParseDefaultFlags>(p, n, keys, nkeys, t);
}

size_t lookup_nocheck(const char* p, size_t n, bool, const LookupKey* keys,
                      size_t nkeys, Touch& t) {
    return lookup_run<kParseDefaultFlags>(p, n, keys, nkeys, t);
}

#ifndef CFB_PARSE_ONLY
// Print speed (D-167): Document::Parse outside the timer, then Document::Accept
// into a Writer over a StringBuffer (compact; the buffer grows as it likes).
bool write(const char* p, size_t n, void (*begin)(), void (*end)(), WriteResult& out) {
    Document d;
    d.Parse(p, n);
    if (d.HasParseError())
        return false;
    StringBuffer         sb;
    Writer<StringBuffer> w(sb);
    begin();
    bool ok = d.Accept(w);
    end();
    if (ok)
        cfb_count_written(out, sb.GetString(), sb.GetSize());
    return ok;
}
#endif

const Adapter a = {"rapidjson", "rapidjson", "json", CFB_VERSION,
                   parse CFB_LOOKUP_CALLBACK(lookup) CFB_WRITE_CALLBACK(write)};
const Adapter b = {"rapidjson-nocheck", "rapidjson", "json", CFB_VERSION,
                   parse_nocheck CFB_LOOKUP_CALLBACK(lookup_nocheck)};
Registrar     r(&a), r2(&b);

} // namespace
