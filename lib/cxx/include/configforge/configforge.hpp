/*
 * configforge.hpp - the C++ interface, one header for every standard.
 *
 * A thin layer over the C API, not a second design. The core is valid
 * C++03, so it compiles under GCC 3.4 and MSVC 2005 alike; what a later
 * standard can say is added by the standard the program is compiled as
 * (D-47) - under C++11 move, an explicit bool and pairs in braces, under
 * C++17 std::optional, std::variant and structured bindings, under C++20
 * concepts, views and std::format, under C++23 std::expected. Nothing a
 * program writes says which; CF_CPP11, CF_CPP17, CF_CPP20 and
 * CF_CPP_EXPECTED say what is on.
 *
 *     cf::Config cfg = cf::app("myapp", argc, argv);
 *     if (!cfg) { std::fputs(cfg.error().message(), stderr); return 1; }
 *     int port = cfg["server"]["port"];
 *
 * Config is a reference-counted handle, so it is copyable and cheap
 * without move semantics and a factory can return it by value. The
 * C++03 core has no `auto`, no smart pointer and no string_view.
 */

#ifndef CONFIGFORGE_HPP
#define CONFIGFORGE_HPP

#include "configforge/configforge.h"

#include <string>
#include <vector>

/* The standard the including program is compiled as. MSVC reports 199711L
   in __cplusplus unless asked otherwise and says the truth in
   _MSVC_LANG. One header for every standard (D-47): under C++11 the
   classes below gain what C++03 cannot say - move, an explicit bool, a
   list of pairs in braces - and nothing they already have changes; the
   C++17 and C++20 parts at the end add functions over them. */
#if defined(_MSVC_LANG) && _MSVC_LANG > __cplusplus
#define CF_CPLUSPLUS _MSVC_LANG
#else
#define CF_CPLUSPLUS __cplusplus
#endif
/* Every standard from C++98 is supported, and support is cumulative
   (D-72, which replaces D-71): C++98 is the floor and is never dropped,
   and each later standard adds to what the one before has, without
   changing it. A program moving from C++03 to C++23 keeps every line
   it wrote and gains the newer spellings beside them:

     98  Config, Builder, Key<T>, Binding, Error, iteration
     11  move, explicit bool, braces, std::function callbacks
     17  std::optional, std::string_view, std::variant
     20  concepts, ranges, std::format, std::span
     23  std::expected

   CF_CXX_LEVEL says which of these the including program has. */
#if CF_CPLUSPLUS >= 201103L
#define CF_CPP11 1
#include <cstring>
#include <exception>
#include <functional>
#include <initializer_list>
#include <type_traits>
#include <utility>
#else
#define CF_CPP11 0
#endif

/* C++17 and C++20 by what the library has, not only by what the
   compiler says: GCC 12 says C++20 and has no <format>, and a header
   that refused to compile there would be worse than one that offers
   C++17's part. */
#if CF_CPP11 && defined(__has_include)
#if __has_include(<version>)
#include <version>
#endif
#endif
#if CF_CPLUSPLUS >= 201703L && defined(__has_include)
#if __has_include(<optional>) && __has_include(<string_view>) && __has_include(<variant>)
#define CF_CPP17 1
#endif
#endif
#ifndef CF_CPP17
#define CF_CPP17 0
#endif
#if CF_CPP17
#include <optional>
#include <string_view>
#endif
#if CF_CPP17 && CF_CPLUSPLUS >= 202002L && defined(__cpp_concepts) &&                  \
    defined(__cpp_lib_ranges) && defined(__cpp_lib_format) && defined(__cpp_lib_span)
#define CF_CPP20 1
#else
#define CF_CPP20 0
#endif
/* C++26's reflection, by what the compiler and the library have (GCC 16 with
   -freflection): cf::load reads a struct's members itself then. */
#if CF_CPP20 && defined(__cpp_impl_reflection) && defined(__has_include)
#if __has_include(<meta>)
#define CF_CPP_REFLECTION 1
#endif
#endif
#ifndef CF_CPP_REFLECTION
#define CF_CPP_REFLECTION 0
#endif
/* Whether the program is compiled with exceptions. Without them nothing here is
   thrown or caught: cf::load is not there, cf::try_load is. */
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
#define CF_CPP_EXCEPTIONS 1
#else
#define CF_CPP_EXCEPTIONS 0
#endif
/* What can be a constant from C++11 is one (D-75): a Key, and through it
   the name, range and default the compiler checks. Nothing in C++98,
   where the same code runs at run time and the library checks as it
   always has. */
#if CF_CPP11
#define CF_CXX_CONSTEXPR constexpr
#else
#define CF_CXX_CONSTEXPR
#endif
#if CF_CPP20 && defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
#define CF_CXX_LEVEL 23
#elif CF_CPP20
#define CF_CXX_LEVEL 20
#elif CF_CPP17
#define CF_CXX_LEVEL 17
#elif CF_CPP11
#define CF_CXX_LEVEL 11
#else
#define CF_CXX_LEVEL 98
#endif

namespace configforge {

/* ------------------------------------------------------------------ *
 * Error
 * ------------------------------------------------------------------ */

/* Owns the text of its cf_error (D-176): a copy goes through cf_error_copy,
   never by value, because the texts may point into the struct itself. */
class Error {
  public:
    Error() : e_(fresh()) {
    }
    explicit Error(const cf_error& e) : e_(fresh()) {
        cf_error_copy(&e_, &e);
    }
    Error(const Error& o) : e_(fresh()) {
        cf_error_copy(&e_, &o.e_);
    }
    Error& operator=(const Error& o) {
        if (this != &o) {
            cf_error_copy(&e_, &o.e_);
        }
        return *this;
    }
    ~Error() {
        cf_error_clear(&e_);
    }

    int code() const {
        return e_.code;
    }
    int reason() const {
        return e_.reason;
    }
    const char* reason_name() const {
        return cf_reason_name(e_.reason);
    }
    unsigned int line() const {
        return e_.where.line;
    }
    unsigned int column() const {
        return e_.where.col;
    }
    const char* message() const {
        return e_.message;
    }
    const char* key() const {
        return e_.key;
    }
    const char* source() const {
        return e_.source;
    }
    const char* name() const {
        return cf_code_name((cf_code)e_.code);
    }
    bool ok() const {
        return e_.code == CF_OK;
    }

    cf_error* raw() {
        return &e_;
    }
    const cf_error* raw() const {
        return &e_;
    }

  private:
    /* A cleared error holds nothing of its own, so it may be returned and
       copied by value once, to start `e_`. */
    static cf_error fresh() {
        cf_error e = CF_ERROR_INIT;
        return e;
    }

    cf_error e_;
};

/* ------------------------------------------------------------------ *
 * Key
 *
 * A key declared once, with its type and default, and then used both
 * to define the contract and to read it - so the default is written in
 * one place and the reader cannot ask for the wrong type:
 *
 *     static const cf::Key<int> port("server.port", 8080, 1, 65535);
 *     cf::Config cfg = cf::Builder().define(port).create();
 *     int p = cfg[port];
 *
 * T is one of bool, int, long, cf_i64, double and std::string; any
 * other is refused at compile time, by Builder::define having no
 * overload for it. A key without a range has lo == hi, as in
 * cf_builder_int.
 *
 * From C++11 a Key of a number or a bool can be a constant, and then the
 * compiler checks it by the library's rule (D-75): a name the library
 * would refuse, a range whose low end is above its high end, or a default
 * outside its own range is a compile error, and the error names which -
 *
 *     constexpr cf::Key<int> port("Server.Port", 8080);
 *     // error: call to non-constexpr function
 *     //        'configforge::detail::not_a_canonical_key_dotted_lowercase_ascii'
 *
 * `constexpr` or C++20's `constinit` asks for the check; a Key that is
 * neither is checked when the configuration is created, as in C++98 and
 * as one made from a name known only at run time always is. The library
 * checks every key at create whatever the standard. A Key<std::string>
 * cannot be a constant before std::string can, and is checked there.
 * ------------------------------------------------------------------ */

namespace detail {
/* One character of a canonical key, and the rest of one from `i`, `seg`
   being the length of the segment so far: cf_key_valid's rule, a step a
   function, as C++11's constexpr wants one expression each. A key at
   CF_KEY_MAX bytes is refused before the recursion goes deeper. */
inline CF_CXX_CONSTEXPR bool key_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
}
inline CF_CXX_CONSTEXPR bool key_from(const char* k, size_t i, size_t seg);
inline CF_CXX_CONSTEXPR bool key_char_from(const char* k, size_t i, size_t seg) {
    return key_char(k[i]) && key_from(k, i + 1, seg + 1);
}
inline CF_CXX_CONSTEXPR bool key_dot_from(const char* k, size_t i, size_t seg) {
    return (k[i] == '.') ? (seg > 0 && key_from(k, i + 1, 0))
                         : key_char_from(k, i, seg);
}
inline CF_CXX_CONSTEXPR bool key_end_from(const char* k, size_t i, size_t seg) {
    return (k[i] == '\0') ? (seg > 0) : key_dot_from(k, i, seg);
}
inline CF_CXX_CONSTEXPR bool key_from(const char* k, size_t i, size_t seg) {
    return (i < (size_t)CF_KEY_MAX) && key_end_from(k, i, seg);
}

/* Each is called only where a check has failed, and none is constexpr:
   in a constant expression the call is the compile error, and its name
   the message. At run time each hands its argument back unchanged, and
   the library refuses the definition at create, as it always has. */
inline const char* not_a_canonical_key_dotted_lowercase_ascii(const char* k) {
    return k;
}
template <typename T> inline T a_range_whose_low_end_is_above_its_high_end(T d) {
    return d;
}
template <typename T> inline T a_default_outside_its_own_range(T d) {
    return d;
}

/* The default, checked against its range as cf_define checks it: no
   range when lo == hi. Text has no range for the library to check. */
template <typename T> inline CF_CXX_CONSTEXPR T in_range(T d, T lo, T hi) {
    return (d < lo || hi < d) ? a_default_outside_its_own_range(d) : d;
}
template <typename T> inline CF_CXX_CONSTEXPR T in_ordered_range(T d, T lo, T hi) {
    return (hi < lo) ? a_range_whose_low_end_is_above_its_high_end(d)
                     : in_range(d, lo, hi);
}
template <typename T> inline CF_CXX_CONSTEXPR T in_own_range(T d, T lo, T hi) {
    return (lo == hi) ? d : in_ordered_range(d, lo, hi);
}
inline std::string in_own_range(const std::string& d, const std::string&,
                                const std::string&) {
    return d;
}
} /* namespace detail */

/* The library's rule for a canonical key (cf_key_valid), with the length
   this build allows: non-empty, dotted, no segment empty, each of a-z,
   0-9, '_' and '-'. A constant expression from C++11, so that
   static_assert(cf::key_is_valid("server.port")) holds at compile time;
   a loop where C++14's relaxed constexpr allows one, and in C++98, so
   the recursion and its depth are C++11's alone. */
#if !CF_CPP11 || (defined(__cpp_constexpr) && __cpp_constexpr >= 201304L)
inline CF_CXX_CONSTEXPR bool key_is_valid(const char* key) {
    size_t i = 0, seg = 0;
    if (key == 0) {
        return false;
    }
    for (; key[i] != '\0'; ++i) {
        if (i + 1 >= (size_t)CF_KEY_MAX) {
            return false;
        }
        if (key[i] == '.') {
            if (seg == 0) {
                return false;
            }
            seg = 0;
        } else if (!detail::key_char(key[i])) {
            return false;
        } else {
            ++seg;
        }
    }
    return seg > 0;
}
#else
inline CF_CXX_CONSTEXPR bool key_is_valid(const char* key) {
    return key != 0 && detail::key_from(key, 0, 0);
}
#endif

namespace detail {
inline CF_CXX_CONSTEXPR const char* canonical(const char* k) {
    return key_is_valid(k) ? k : not_a_canonical_key_dotted_lowercase_ascii(k);
}
} /* namespace detail */

template <typename T> class Key {
  public:
    explicit CF_CXX_CONSTEXPR Key(const char* name, T dflt = T(), unsigned flags = 0)
        : name_(detail::canonical(name)), dflt_(dflt), lo_(), hi_(), flags_(flags) {
    }
    CF_CXX_CONSTEXPR Key(const char* name, T dflt, T lo, T hi, unsigned flags = 0)
        : name_(detail::canonical(name)), dflt_(detail::in_own_range(dflt, lo, hi)),
          lo_(lo), hi_(hi), flags_(flags) {
    }

    CF_CXX_CONSTEXPR const char* name() const {
        return name_;
    }
    CF_CXX_CONSTEXPR const T& fallback() const {
        return dflt_;
    }
    CF_CXX_CONSTEXPR const T& lo() const {
        return lo_;
    }
    CF_CXX_CONSTEXPR const T& hi() const {
        return hi_;
    }
    CF_CXX_CONSTEXPR unsigned flags() const {
        return flags_;
    }

  private:
    const char* name_;
    T           dflt_;
    T           lo_, hi_;
    unsigned    flags_;
};

namespace detail {
/* cf_i64 where it is a type of its own, and a stand-in nobody passes
   where it is long, so the overloads below are never one twice. */
template <typename A, typename B> struct is_same {
    enum { value = 0 };
};
template <typename A> struct is_same<A, A> {
    enum { value = 1 };
};
struct no_i64 {
    operator cf_i64() const {
        return 0;
    }
};
template <int same_as_long> struct pick_i64 {
    typedef cf_i64 type;
};
template <> struct pick_i64<1> {
    typedef no_i64 type;
};
typedef pick_i64<is_same<cf_i64, long>::value>::type i64;

/* The definition for each type a Key may have; the builder copies the
   key and a text default, so neither has to outlive it. */
inline void define_key(cf_builder* b, const Key<bool>& k) {
    cf_builder_bool(b, k.name(), k.fallback() ? CF_TRUE : CF_FALSE, k.flags());
}
inline void define_key(cf_builder* b, const Key<int>& k) {
    cf_builder_int(b, k.name(), k.fallback(), k.lo(), k.hi(), k.flags());
}
inline void define_key(cf_builder* b, const Key<long>& k) {
    cf_builder_int(b, k.name(), k.fallback(), k.lo(), k.hi(), k.flags());
}
inline void define_key(cf_builder* b, const Key<i64>& k) {
    cf_builder_int(b, k.name(), k.fallback(), k.lo(), k.hi(), k.flags());
}
inline void define_key(cf_builder* b, const Key<std::string>& k) {
    cf_builder_text(b, k.name(), k.fallback().c_str(), k.flags());
}
#if CF_WITH_REAL
inline void define_key(cf_builder* b, const Key<double>& k) {
    cf_builder_real(b, k.name(), k.fallback(), k.lo(), k.hi(), k.flags());
}
#endif

/* Keeps a template argument out of deduction, so a field's default
   may be "0.0.0.0" for a std::string member. */
template <typename T> struct same {
    typedef T type;
};

/* The reads Config::get makes, one overload a type. A const char*
   would otherwise convert to bool and read as a pointer made of it, so
   it gets an overload whose result nothing can be cast from: read text
   as std::string. */
struct read_text_as_std_string {};
read_text_as_std_string read(const cf_config* c, const char* key, const char* f);
inline bool             read(const cf_config* c, const char* key, bool f) {
    return cf_get_bool(c, key, f ? CF_TRUE : CF_FALSE) != CF_FALSE;
}
inline int read(const cf_config* c, const char* key, int f) {
    return (int)cf_get_int(c, key, (cf_i64)f);
}
inline long read(const cf_config* c, const char* key, long f) {
    return (long)cf_get_int(c, key, (cf_i64)f);
}
inline cf_i64 read(const cf_config* c, const char* key, i64 f) {
    return cf_get_int(c, key, f);
}
#if CF_WITH_REAL
inline double read(const cf_config* c, const char* key, double f) {
    return cf_get_real(c, key, f);
}
#endif
inline std::string read(const cf_config* c, const char* key, const std::string& f) {
    const char* p = cf_get_text(c, key, 0);
    return (p != 0) ? std::string(p) : f;
}
} /* namespace detail */

class Setting;
template <typename S> class Binding;

/* ------------------------------------------------------------------ *
 * Config
 *
 * Reference counted rather than move-only, because C++03 has no move
 * and a non-copyable object cannot be returned from a factory without
 * the copy elision that older compilers do not promise.
 * ------------------------------------------------------------------ */

class Config {
  public:
    Config() : c_(0), rc_(0) {
    }
    Config(const Config& o) : c_(o.c_), rc_(o.rc_) {
        retain();
    }
    ~Config() {
        release();
    }

    Config& operator=(const Config& o) {
        if (this != &o) {
            release();
            c_  = o.c_;
            rc_ = o.rc_;
            retain();
        }
        return *this;
    }

    /* Explicit rather than an operator bool, which in C++03 would let
       a Config be compared with an int by accident. */
    bool valid() const {
        return c_ != 0;
    }
    bool operator!() const {
        return c_ == 0;
    }
#if CF_CPP11
    explicit operator bool() const {
        return c_ != 0;
    }

    /* A move takes the handle and leaves an invalid one, with no count
       to touch. */
    Config(Config&& o) noexcept : c_(o.c_), rc_(o.rc_), err_(o.err_) {
        o.c_  = 0;
        o.rc_ = 0;
    }
    Config& operator=(Config&& o) noexcept {
        if (this != &o) {
            release();
            c_    = o.c_;
            rc_   = o.rc_;
            err_  = o.err_;
            o.c_  = 0;
            o.rc_ = 0;
        }
        return *this;
    }
#endif

    const Error& error() const {
        return err_;
    }

    /* Reads do not fail. Everything that can go wrong was detected
       while the configuration was being built and reported there. */
    template <typename T> T get(const char* key, T fallback) const;

    /* A declared key, read as its own type with its own default. */
    template <typename T> T get(const Key<T>& k) const {
        return get<T>(k.name(), k.fallback());
    }
    template <typename T> T operator[](const Key<T>& k) const {
        return get<T>(k.name(), k.fallback());
    }

    /* A key by name, typed where it is used and not before:
       `int port = cfg["server"]["port"];`. See Setting. */
    Setting operator[](const char* key) const;

    std::string text(const char* key, const char* fallback = "") const {
        const char* p = cf_get_text(c_, key, fallback);
        return std::string(p != 0 ? p : "");
    }

    /* A number's literal as its document spelt it, when Builder::numbers
       asked for it (cf_get_number_text, D-241): a view into the snapshot
       under C++17 (nullopt when there is none), else a terminated string
       or NULL. */
#if CF_CPP17
    std::optional<std::string_view> number_text(const char* key) const {
        size_t      n = 0;
        const char* p = cf_get_number_text(c_, key, &n);
        if (p == 0) {
            return std::nullopt;
        }
        return std::string_view(p, n);
    }
#else
    const char* number_text(const char* key) const {
        return cf_get_number_text(c_, key, 0);
    }
#endif

    bool has(const char* key) const {
        return cf_has(c_, key) != CF_FALSE;
    }

    /* Read coverage (Builder::trackReads); asking is not a read. */
    bool tracksReads() const {
        return cf_tracks_reads(c_) != CF_FALSE;
    }

    bool wasRead(const char* key) const {
        return cf_was_read(c_, key) != CF_FALSE;
    }

    size_t readCount() const {
        return cf_read_count(c_);
    }

    cf_type typeOf(const char* key) const {
        return cf_type_of(c_, key);
    }

    /* ---------------------------------------------------------- *
     * Walking a prefix
     *
     * Written as begin/end over a real iterator type rather than a
     * callback, because that is valid C++03 *and* it makes range-for
     * work on C++11 and later without a second interface. A wrapper
     * that covers half its library is worse than none: it lets someone
     * believe they can stay in C++ and then drops them into C.
     * ---------------------------------------------------------- */

    class Entry {
      public:
        Entry() : it_(0) {
        }
        explicit Entry(const cf_iter* it) : it_(it) {
        }

        std::string key() const {
            return std::string(it_->key, it_->keylen);
        }
        std::string name() const {
            return std::string(it_->name, it_->namelen);
        }

        bool isTable() const {
            return it_->value == 0;
        }
        cf_type type() const {
            return it_->value ? it_->value->type : CF_TYPE_NULL;
        }

        std::string text() const {
            char tmp[CF_VALUE_TEXT_MAX];
            if (it_->value == 0) {
                return std::string();
            }
            if (it_->value->type == CF_TYPE_TEXT) {
                return std::string(it_->value->u.t.p, it_->value->u.t.n);
            }
            return std::string(tmp, cf_value_to_text(it_->value, tmp, sizeof tmp));
        }

      private:
        const cf_iter* it_;
    };

    class Range {
      public:
        class iterator {
          public:
            iterator() : done_(true) {
            }
            explicit iterator(const Range* r) : done_(false), it_(r->start_) {
                advance();
            }

            bool operator!=(const iterator& o) const {
                return done_ != o.done_;
            }
            iterator& operator++() {
                advance();
                return *this;
            }
            Entry operator*() const {
                return Entry(&it_);
            }

          private:
            void advance() {
                if (!done_ && !cf_iter_next(&it_)) {
                    done_ = true;
                }
            }
            bool    done_;
            cf_iter it_;
        };

        Range(const cf_config* c, const char* prefix, bool children) {
            /* A start that fails leaves the iterator empty, which is the
               range's answer too: nothing to walk. */
            if (children) {
                (void)cf_iter_children(&start_, c, prefix);
            } else {
                (void)cf_iter_keys(&start_, c, prefix);
            }
        }
        iterator begin() const {
            return iterator(this);
        }
        iterator end() const {
            return iterator();
        }

      private:
        friend class iterator;
        cf_iter start_;
    };

    /* Every key under a prefix. */
    Range keys(const char* prefix = 0) const {
        return Range(c_, prefix, false);
    }

    /* Each distinct immediate child, once: how a program discovers what
       is configured rather than being told in advance. */
    Range children(const char* prefix) const {
        return Range(c_, prefix, true);
    }

    size_t arrayCount(const char* key) const {
        return cf_array_count(c_, key);
    }

    /* ---------------------------------------------------------- *
     * Writing and reporting
     * ---------------------------------------------------------- */

    /* An overrides file: what a source configured, and nothing nobody
       touched. Throws nothing; an empty string means the error is in
       `err`. */
    std::string emit(const char* format, cf_emit_what what = CF_EMIT_CONFIGURED,
                     Error* err = 0) const {
        Error  local;
        Error& e = (err != 0) ? *err : local;
        size_t n = cf_emit(c_, format, what, 0, 0, 0, e.raw());
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_emit(c_, format, what, 0, &s[0], n + 1, e.raw());
        return s;
    }

    /* Export configured values; a null format uses the target extension. */
    bool writeFile(const char* path, const char* format = 0, Error* err = 0) const {
        return cf_write_file(c_, path, format, err != 0 ? err->raw() : 0) != 0;
    }

    /* `info` starts from CF_REPORT_INFO_INIT; one that does not is
       refused, and the string is empty (D-51). */
    std::string report(const cf_report_info& info) const {
        size_t n = cf_report(c_, &info, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_report(c_, &info, &s[0], n + 1);
        return s;
    }

    std::string explain(const char* key) const {
        return render(key);
    }
    /* With every secret shown (2.15, D-329): who reads the text is the caller's to
       answer for. */
    std::string explain_revealed(const char* key) const {
        size_t n = cf_explain_revealed(c_, key, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_explain_revealed(c_, key, &s[0], n + 1);
        return s;
    }
    std::string inspect() const {
        return render(0);
    }

    /* The contract as a JSON Schema, for editors (cf_schema). */
    std::string schema(const char* title) const {
        size_t n = cf_schema(c_, title, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_schema(c_, title, &s[0], n + 1);
        return s;
    }

    /* The --help text of the program, from its contract; `prefix` is that of the
       environment's variables, or null to leave them out (cf_usage). */
    std::string usage(const char* program, const char* prefix = 0) const {
        size_t n = cf_usage(c_, program, prefix, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_usage(c_, program, prefix, &s[0], n + 1);
        return s;
    }

    /* What changed since `before`, a line per key with where each new
       value came from and secrets redacted (cf_diff_text): the line a
       reload should log. */
    std::string changesSince(const Config& before) const {
        size_t n = cf_diff_text(before.c_, c_, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_diff_text(before.c_, c_, &s[0], n + 1);
        return s;
    }

    /* ---------------------------------------------------------- *
     * Changing and keeping
     * ---------------------------------------------------------- */

    /* A new snapshot with `pairs` applied as a source named `source`
       (cf_derive). This one is unchanged, so a reader holding it keeps
       what it had; an invalid change gives an invalid Config whose
       error() says why. */
    Config derive(const char* source, const cf_pair* pairs, size_t count) const {
        Error      e;
        cf_config* c = cf_derive(c_, source, pairs, count, e.raw());
        return Config(c, e);
    }
#if CF_CPP11
    /* cfg.derive("admin", {{"log.level", "debug"}}) */
    Config derive(const char* source, std::initializer_list<cf_pair> pairs) const {
        return derive(source, pairs.begin(), pairs.size());
    }
#endif

    /* Keep a change in a source the program granted (cf_write): the
       source must be able to be written, be granted, and the contract
       must accept every item, or nothing is written. */
    bool write(const char* target, const cf_write_item* items, size_t count,
               const char* meta = 0, Error* err = 0) const {
        Error  local;
        Error& e = (err != 0) ? *err : local;
        return cf_write(c_, target, items, count, meta, e.raw()) != CF_FALSE;
    }

    cf_u64 digest() const {
        return cf_digest(c_);
    }
    /* cf_fingerprint: for logs and traces; a secret only by its digest. */
    cf_u64 fingerprint() const {
        return cf_fingerprint(c_);
    }
    std::string fingerprintText() const {
        char t[24];
        cf_fingerprint_format(cf_fingerprint(c_), t, sizeof t);
        return std::string(t);
    }
    size_t count() const {
        return cf_count(c_);
    }

    /* Whether a file it was read from has moved on: a hint worth acting
       on, not a guarantee. See cf_changed. */
    bool changed() const {
        return cf_changed(c_) != CF_FALSE;
    }

    const cf_config* raw() const {
        return c_;
    }

  private:
    friend class Builder;
    friend class Live;
    friend class Edit;

    Config(cf_config* c, const Error& e) : c_(c), rc_(0), err_(e) {
        if (c_ != 0) {
            hold owner(c_);
            rc_     = new int(1);
            owner.c = 0;
        }
    }

    /* Frees the configuration when the count has no room. */
    struct hold {
        explicit hold(cf_config* given) : c(given) {
        }
        ~hold() {
            cf_config_free(c);
        }
        cf_config* c;
    };

    void retain() {
        if (rc_ != 0) {
            ++*rc_;
        }
    }
    void release() {
        if (rc_ != 0 && --*rc_ == 0) {
            delete rc_;
            cf_config_free(c_);
        }
        rc_ = 0;
        c_  = 0;
    }

    std::string render(const char* key) const {
        size_t n = key ? cf_explain(c_, key, 0, 0) : cf_inspect(c_, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        /* &s[0] is contiguous in practice on every C++03 library and
           guaranteed from C++11; the terminator is written into the
           extra byte std::string keeps, which is why the buffer is
           handed over as n + 1. */
        if (key) {
            cf_explain(c_, key, &s[0], n + 1);
        } else {
            cf_inspect(c_, &s[0], n + 1);
        }
        return s;
    }

    cf_config* c_;
    int*       rc_;
    Error      err_;
};

/* An overload a type, not a specialization: where cf_i64 is long (C++11
   and later on LP64 systems) a specialization for each would be one
   specialization twice. */
template <typename T> inline T Config::get(const char* key, T fallback) const {
    return (T)detail::read(c_, key, fallback);
}

/* ------------------------------------------------------------------ *
 * Setting
 *
 * One key of a configuration, named a part at a time and typed where it
 * is read:
 *
 *     int         port = cfg["server"]["port"];
 *     std::string host = cfg["server.host"];
 *     if (cfg["tls"]["enabled"]) { ... }
 *
 * No fallback is passed, because the contract has one: a defined key
 * always has a value, and its default is the one written in the
 * definition. A key that is neither defined nor set reads as T() - 0,
 * false, "" - and exists() is how to tell. Compare with as<T>(), not
 * with ==: a conversion to any type cannot also choose one for a
 * comparison.
 *
 * It holds the Config, so it stays valid however long it is kept.
 * ------------------------------------------------------------------ */

class Setting {
  public:
    Setting(const Config& c, const std::string& key) : c_(c), key_(key) {
    }

    Setting operator[](const char* child) const {
        return Setting(c_, key_.empty() ? std::string(child) : key_ + "." + child);
    }

    const std::string& key() const {
        return key_;
    }
    const Config& config() const {
        return c_;
    }
    bool exists() const {
        return c_.has(key_.c_str());
    }
    cf_type type() const {
        return c_.typeOf(key_.c_str());
    }

    template <typename T> T as() const {
        return c_.get<T>(key_.c_str(), T());
    }
    template <typename T> T as(const T& fallback) const {
        return c_.get<T>(key_.c_str(), fallback);
    }
    template <typename T> operator T() const {
        return as<T>();
    }

    std::string text() const {
        return c_.text(key_.c_str());
    }
    std::string explain() const {
        return c_.explain(key_.c_str());
    }

  private:
    Config      c_;
    std::string key_;
};

inline Setting Config::operator[](const char* key) const {
    return Setting(*this, key != 0 ? key : "");
}

/* ------------------------------------------------------------------ *
 * Edit: create, update and delete as one change (cf_edit.h)
 *
 *     cf::Edit e(cfg, "store");
 *     e.set("pool.size", 32).set("log.level", "debug").unset("feature.beta");
 *     if (!e.commit("admin, 2026-10-30: incident 42", &err)) { ... }
 *
 * Commits once; an edit not committed is dropped, nothing written.
 * ------------------------------------------------------------------ */

class Edit {
  public:
    Edit(const Config& c, const char* target) : e_(0), err_() {
        e_ = cf_edit_begin(c.c_, target, err_.raw());
    }
    ~Edit() {
        cf_edit_abort(e_);
    }

    Edit& set(const char* key, const char* text) {
        (void)cf_edit_set_text(e_, key, text);
        return *this;
    }
    Edit& set(const char* key, const std::string& text) {
        /* One with a NUL character in it is no text of a key: refused, not cut. */
        return set(key, (text.find('\0') == std::string::npos) ? text.c_str() : 0);
    }
    Edit& set(const char* key, int v) {
        (void)cf_edit_set_int(e_, key, v);
        return *this;
    }
    Edit& set(const char* key, cf_i64 v) {
        (void)cf_edit_set_int(e_, key, v);
        return *this;
    }
    Edit& set(const char* key, bool v) {
        (void)cf_edit_set_bool(e_, key, v ? CF_TRUE : CF_FALSE);
        return *this;
    }
#if CF_WITH_REAL
    Edit& set(const char* key, double v) {
        (void)cf_edit_set_real(e_, key, v);
        return *this;
    }
#endif
    Edit& unset(const char* key) {
        (void)cf_edit_unset(e_, key);
        return *this;
    }
    size_t size() const {
        return cf_edit_count(e_);
    }
    /* Only what changes: what the configuration already says, of the keys after the
       first `from`, goes out of the edit again (cf_edit_changes, 2.9). */
    Edit& changes(size_t from = 0) {
        (void)cf_edit_changes(e_, from);
        return *this;
    }
    cf_edit* raw() const {
        return e_;
    }

    /* Check and write the whole change; false, with `err` saying why,
       when nothing was written. The edit is spent either way. */
    bool commit(const char* note = 0, Error* err = 0) {
        Error&   e = (err != 0) ? *err : err_;
        cf_edit* d = e_;
        e_         = 0;
        if (d == 0) {
            return false; /* err_ says why the edit could not begin */
        }
        return cf_edit_commit(d, note, e.raw()) != CF_FALSE;
    }

  private:
    Edit(const Edit&);
    Edit&    operator=(const Edit&);
    cf_edit* e_;
    Error    err_;
};

/* ------------------------------------------------------------------ *
 * Builder
 *
 * Chained, because in C++ a definition block can read as a block. The
 * first failure is still held and reported once by create(), so the
 * chain has no error checks in the middle of it.
 * ------------------------------------------------------------------ */

class Builder {
  public:
    Builder() : b_(cf_build(0)) {
    }
    explicit Builder(const char* appName, int argc, char* const* argv)
        : b_(cf_app_builder(appName, argc, argv)) {
    }
    ~Builder() {
        if (b_ != 0) {
            cf_builder_abort(b_);
        }
    }
#if CF_CPP11
    Builder(Builder&& o) noexcept : b_(o.b_) {
        o.b_ = 0;
    }
    Builder& operator=(Builder&& o) noexcept {
        if (this != &o) {
            if (b_ != 0) {
                cf_builder_abort(b_);
            }
            b_   = o.b_;
            o.b_ = 0;
        }
        return *this;
    }
    Builder(const Builder&)            = delete;
    Builder& operator=(const Builder&) = delete;
#endif

    /* cli(), env() and memory() borrow what they are given until
       create(), as the C calls do: a std::vector<char*> that has gone out
       of scope by then is read after it is gone. */
    Builder& cli(const char* name, int rank, int argc, char* const* argv) {
        if (b_) {
            cf_builder_cli(b_, name, rank, argc, argv);
        }
        return *this;
    }

    /* Response files (@file) on, for a builder made with the
       (appName, argc, argv) constructor (cf_builder_response_files,
       1.5.0); off by default. A file that cannot be read is held and
       reported by create(). */
    Builder& responseFiles() {
        if (b_) {
            cf_builder_response_files(b_);
        }
        return *this;
    }

    Builder& env(const char* name, int rank, const char* prefix,
                 char* const* environment) {
        if (b_) {
            cf_builder_env(b_, name, rank, prefix, environment);
        }
        return *this;
    }

    /* `encoding` names the encoding the file is written in when that is not
       UTF-8 ("windows-1254", "latin5", "utf-16le"...: cf_encoding_by_name;
       a UTF-16 file with its byte-order mark needs none). A name the
       library does not know is refused by create(), as a flag it does not
       know is (D-108). */
    Builder& file(const char* name, int rank, const char* path, const char* format = 0,
                  unsigned flags = 0, const char* encoding = 0) {
        if (b_) {
            if (encoding != 0) {
                unsigned found = 0;
                /* Bits no encoding has: the builder's own refusal. */
                flags |= cf_encoding_by_name(encoding, &found)
                             ? found
                             : (unsigned)CF_ENCODING_MASK;
            }
            cf_builder_file(b_, name, rank, path, format, flags);
        }
        return *this;
    }

    /* A program's files from where its platform keeps them (cf_builder_app_files):
       config.<format> of the system and of the user, and a profile's. */
    Builder& app_files(const char* name, const char* format) {
        if (b_) {
            (void)cf_builder_app_files(b_, name, format);
        }
        return *this;
    }

    /* The nearest directory with one of `files`, from `from` (0: the current one) up
       to the project's root, which has one of `roots` (0: ".git"), gives the file
       (cf_builder_search_up, 2.9). A NULL ends each list. */
    Builder& search_up(const char* name, int rank, const char* const* files,
                       unsigned flags = 0, const char* from = 0,
                       const char* const* roots = 0) {
        if (b_) {
            (void)cf_builder_search_up(b_, name, rank, from, files, roots, flags);
        }
        return *this;
    }

    /* In every file added after this, [profile.production] is over the keys beside it
       when that is the profile (cf_builder_profiles, 2.9). 0 for `active` finds it in
       the command line and the environment, 0 for `table` is "profile". */
    Builder& profiles(const char* active = 0, const char* table = 0) {
        if (b_) {
            (void)cf_builder_profiles(b_, table, active);
        }
        return *this;
    }

    /* "${name::text}" in a value is what `fn` makes of the text (cf_builder_decoder,
       2.9); the key must be sensitive unless `flags` has CF_DECODES_PLAIN. */
    Builder& decoder(const char* name, cf_decode_fn fn, void* user = 0,
                     unsigned flags = 0) {
        if (b_) {
            (void)cf_builder_decoder(b_, name, fn, user, flags);
        }
        return *this;
    }

#if CF_CPP11
    /* The same with a callable, `bool (const std::string& text, std::string& out,
       std::string& why)`. It is borrowed: it lives as long as the configuration. One
       that throws refuses the text, and what it threw is not shown. */
    template <class F>
    typename std::enable_if<std::is_convertible<decltype(std::declval<F&>()(
                                                    std::declval<const std::string&>(),
                                                    std::declval<std::string&>(),
                                                    std::declval<std::string&>())),
                                                bool>::value,
                            Builder&>::type
    decoder(const char* name, F& fn, unsigned flags = 0) {
        return decoder(name, &Builder::template decode_with<F>,
                       const_cast<void*>(static_cast<const void*>(&fn)), flags);
    }
#endif

    Builder& read(const char* path, const char* format = 0) {
        if (b_) {
            cf_builder_read(b_, path, format);
        }
        return *this;
    }

    /* A file read by a codec the caller supplies (cf_builder_file_codec).
       A name of its own rather than a file() overload, which a literal 0
       for the format would make ambiguous. */
    Builder& fileWith(const char* name, int rank, const char* path,
                      const struct cf_codec* codec, unsigned flags = 0) {
        if (b_) {
            cf_builder_file_codec(b_, name, rank, path, codec, flags);
        }
        return *this;
    }

    /* A file whose "$include" and "$import" members read other files
       (cf_builder_file_with, D-228; experimental in 2.1). `extensions`
       names what is on, as cf_extensions_parse reads it ("include,import",
       "all"); `root` is the directory the file loader may reach (0: the
       file's own) and `maxDepth` how deep includes nest (0: unlimited; 16
       is the library's default). A name that is not an extension is
       refused by create(). Named as it is because fileWith is the codec's. */
    Builder& fileWithOptions(const char* name, int rank, const char* path,
                             const char* extensions, const char* root = 0,
                             size_t maxDepth = 16, unsigned flags = 0,
                             const char* format = 0) {
        if (b_) {
            cf_file_source_options o;
            unsigned               bits = 0;

            cf_file_source_options_init(&o);
            /* A bit no extension has makes the builder refuse the call, with
               its own message, for a name it could not read. */
            o.extensions =
                (extensions != 0 && cf_extensions_parse(extensions, &bits, 0))
                    ? bits
                    : 0x80000000u;
            o.format    = format;
            o.flags     = flags;
            o.root      = root;
            o.max_depth = maxDepth;
            (void)cf_builder_file_with(b_, name, rank, path, &o);
        }
        return *this;
    }

    /* The table `part` of a file, "tool.myapp", as if it were the file, and
       every key of it under `under`; 0 for either is none (2.9, D-293). */
    Builder& filePart(const char* name, int rank, const char* path, const char* part,
                      const char* under = 0, unsigned flags = 0,
                      const char* format = 0) {
        if (b_) {
            cf_file_source_options o;

            cf_file_source_options_init(&o);
            o.format = format;
            o.flags  = flags;
            o.part   = part;
            o.under  = under;
            (void)cf_builder_file_with(b_, name, rank, path, &o);
        }
        return *this;
    }

    /* The file that the value of `key` chooses, put in the place of the `*` in
       `pattern`, "conf/db-*.toml"; `under` as in filePart (cf_builder_file_by, 2.9). */
    Builder& fileBy(const char* key, const char* pattern, int rank = CF_RANK_USER_FILE,
                    const char* under = 0, unsigned flags = 0, const char* name = 0) {
        if (b_) {
            cf_file_source_options o;

            cf_file_source_options_init(&o);
            o.flags = flags;
            o.under = under;
            (void)cf_builder_file_by(b_, name, rank, key, pattern, &o);
        }
        return *this;
    }

    /* A codec for the files and directories added after it, and for
       emit (cf_builder_codec, D-68). */
    Builder& codec(const struct cf_codec* c) {
        if (b_) {
            cf_builder_codec(b_, c);
        }
        return *this;
    }

    Builder& dotenv(const char* name, int rank, const char* path, const char* prefix,
                    unsigned flags = 0) {
        if (b_) {
            cf_builder_dotenv(b_, name, rank, path, prefix, flags);
        }
        return *this;
    }

    /* A drop-in directory, conf.d style. */
    Builder& dir(const char* name, int rank, const char* path, const char* format = 0,
                 unsigned flags = 0) {
        if (b_) {
            cf_builder_dir(b_, name, rank, path, format, flags);
        }
        return *this;
    }

    /* A directory of secrets, one file a key (cf_source_secrets). */
    Builder& secrets(const char* name, int rank, const char* path,
                     const char* prefix = 0, unsigned flags = 0) {
        if (b_) {
            cf_builder_secrets(b_, name, rank, path, prefix, flags);
        }
        return *this;
    }

    /* systemd's credentials: the directory $CREDENTIALS_DIRECTORY names,
       read as secrets() reads one (cf_builder_credentials, D-80). A null
       name is "credentials". */
    Builder& credentials(const char* name, int rank, const char* prefix = 0,
                         unsigned flags = 0) {
        if (b_) {
            cf_builder_credentials(b_, name, rank, prefix, flags);
        }
        return *this;
    }

    /* A key of the Windows Registry (cf_builder_registry). */
    Builder& registry(const char* name, int rank, const char* root,
                      unsigned flags = 0) {
        if (b_) {
            cf_builder_registry(b_, name, rank, root, flags);
        }
        return *this;
    }

    /* macOS's user defaults (cf_builder_preferences): macOS only, with
       CF_WITH_PREFERENCES. */
    Builder& preferences(const char* name, int rank, const char* domain,
                         unsigned flags = 0) {
        if (b_) {
            cf_builder_preferences(b_, name, rank, domain, flags);
        }
        return *this;
    }

    /* A SQLite store (CF_WITH_SQLITE); cf_write writes one, granted. */
    Builder& store(const char* name, int rank, const char* path, unsigned flags = 0) {
        if (b_) {
            cf_builder_store(b_, name, rank, path, flags);
        }
        return *this;
    }

    /* A file that the program writes too (cf_builder_overrides, 2.9), and leave to
       write it: there need be none before the first write. */
    Builder& overrides(const char* name, int rank, const char* path) {
        if (b_ && cf_builder_overrides(b_, name, rank, path) != CF_FALSE) {
            cf_builder_writable(b_, name);
        }
        return *this;
    }

    /* Allow cf_write to write this source (cf_builder_writable). */
    Builder& writable(const char* source_name) {
        if (b_) {
            cf_builder_writable(b_, source_name);
        }
        return *this;
    }

    /* Pairs the caller owns, which must outlive the configuration. */
    Builder& memory(const char* name, int rank, const cf_pair* pairs, size_t count) {
        if (b_) {
            cf_builder_memory(b_, name, rank, pairs, count);
        }
        return *this;
    }

    Builder& replay(const char* name, int rank, const char* path, unsigned flags = 0) {
        if (b_) {
            cf_builder_replay(b_, name, rank, path, flags);
        }
        return *this;
    }

    /* The contract from a JSON Schema, as cf_builder_schema reads it. */
    Builder& schema(const char* text, size_t n, const char* name = "<schema>") {
        if (b_) {
            cf_builder_schema(b_, text, n, name);
        }
        return *this;
    }
    Builder& schemaFile(const char* path) {
        if (b_) {
            cf_builder_schema_file(b_, path);
        }
        return *this;
    }

    Builder& defineBool(const char* key, bool dflt, unsigned flags = 0) {
        if (b_) {
            cf_builder_bool(b_, key, dflt ? CF_TRUE : CF_FALSE, flags);
        }
        return *this;
    }

    Builder& defineInt(const char* key, cf_i64 dflt, cf_i64 lo = 0, cf_i64 hi = 0,
                       unsigned flags = 0) {
        if (b_) {
            cf_builder_int(b_, key, dflt, lo, hi, flags);
        }
        return *this;
    }

    Builder& defineText(const char* key, const char* dflt = 0, unsigned flags = 0) {
        if (b_) {
            cf_builder_text(b_, key, dflt, flags);
        }
        return *this;
    }

#if CF_WITH_REAL
    Builder& defineReal(const char* key, double dflt, double lo = 0.0, double hi = 0.0,
                        unsigned flags = 0) {
        if (b_) {
            cf_builder_real(b_, key, dflt, lo, hi, flags);
        }
        return *this;
    }
#endif

    /* One spelling for every scalar type (D-74), the type the default's:
       define("server.port", 8080, 1, 65535), define("tls.enabled", false),
       define("server.host", "0.0.0.0"). C++98; the define* names stay. */
    Builder& define(const char* key, bool dflt, unsigned flags = 0) {
        return defineBool(key, dflt, flags);
    }
    Builder& define(const char* key, int dflt, cf_i64 lo = 0, cf_i64 hi = 0,
                    unsigned flags = 0) {
        return defineInt(key, dflt, lo, hi, flags);
    }
    Builder& define(const char* key, cf_i64 dflt, cf_i64 lo = 0, cf_i64 hi = 0,
                    unsigned flags = 0) {
        return defineInt(key, dflt, lo, hi, flags);
    }
    Builder& define(const char* key, const char* dflt, unsigned flags = 0) {
        return defineText(key, dflt, flags);
    }
    Builder& define(const char* key, const std::string& dflt, unsigned flags = 0) {
        return defineText(key, dflt.c_str(), flags);
    }
#if CF_WITH_REAL
    Builder& define(const char* key, double dflt, double lo = 0.0, double hi = 0.0,
                    unsigned flags = 0) {
        return defineReal(key, dflt, lo, hi, flags);
    }
#endif

    /* A full definition - an enum, a policy, a fallback - for what the
       define* shorthands do not say (cf_def_init, then its fields). */
    Builder& define(const cf_def& d) {
        if (b_) {
            cf_builder_define(b_, &d);
        }
        return *this;
    }

    /* A declared key (Key), defined with its type, default and range. */
    template <typename T> Builder& define(const Key<T>& k) {
        if (b_) {
            detail::define_key(b_, k);
        }
        return *this;
    }

    /* Every field of a Binding, or of anything else that defines a list
       of keys (the C++17 part's Fields). */
    template <typename D> Builder& define(const D& fields) {
        if (b_) {
            fields.defineInto(b_);
        }
        return *this;
    }

    /* An environment variable that also gives `key`, by its whole name:
       envName("server.port", "PORT") (2.8, D-285). */
    Builder& envName(const char* key, const char* name) {
        if (b_) {
            cf_builder_env_name(b_, key, name);
        }
        return *this;
    }

    /* What a table of keys is for, or a command, in the usage: describe("server",
       "Where it listens") (2.9, D-303). */
    Builder& describe(const char* table, const char* text) {
        if (b_) {
            cf_builder_describe(b_, table, text);
        }
        return *this;
    }

    /* One more option for `key`, "p" for -p, and the key that the next argument
       without a dash gives (2.9, D-295). */
    Builder& alias(const char* key, const char* name) {
        if (b_) {
            cf_builder_alias(b_, key, name);
        }
        return *this;
    }
    Builder& argument(const char* key) {
        if (b_) {
            cf_builder_argument(b_, key);
        }
        return *this;
    }

    /* A key space the program cannot know in advance. */
    Builder& open(const char* prefix) {
        if (b_) {
            cf_builder_open(b_, prefix);
        }
        return *this;
    }

    /* How numbers are read: keepText keeps each number's literal for
       Config::number_text (cf_builder_numbers, D-241). */
    Builder& numbers(bool keepText) {
        cf_number_options o;
        cf_number_options_init(&o);
        o.keep_text = keepText ? CF_TRUE : CF_FALSE;
        return numbers(o);
    }

    /* The same with every option: underflow, non-finite numbers, and a
       number past the range as text. */
    Builder& numbers(const cf_number_options& o) {
        if (b_) {
            (void)cf_builder_numbers(b_, &o); /* a failure is held for create */
        }
        return *this;
    }

    /* Lower limits for every document this builder reads (cf_builder_document_limits):
       levels of nesting, the document the first, and bytes of keys and values; 0
       keeps the usual one. A depth past the build's CF_MAX_DEPTH raises it; false,
       and nothing changed, past CF_DEPTH_CEILING. (2.15, D-330, D-331) */
    bool documentLimits(size_t maxDepth, size_t maxBytes = 0) {
        return b_ && cf_builder_document_limits(b_, maxDepth, maxBytes) != CF_FALSE;
    }
    /* The levels of a document that is written; 0 is the number of the readers. */
    bool documentWriteDepth(size_t maxDepth) {
        return b_ && cf_builder_document_write_depth(b_, maxDepth) != CF_FALSE;
    }

    Builder& unknown(cf_unknown_policy p) {
        if (b_) {
            cf_builder_unknown(b_, p);
        }
        return *this;
    }

    /* Record which keys the program reads (cf_builder_track_reads). */
    Builder& trackReads() {
        if (b_) {
            cf_builder_track_reads(b_);
        }
        return *this;
    }

    /* Where what is not an error goes (cf_log.h). `user` must outlive
       every configuration built from here, derived ones included. */
    Builder& log(cf_log_fn fn, void* user = 0, cf_log_level min = CF_LOG_INFO) {
        if (b_) {
            cf_builder_log(b_, fn, user, min);
        }
        return *this;
    }

    /* How loud it is that an optional source or a key is not there: a source's name or
       path, a key, or 0 for everything. CF_MISSING_SILENT, CF_LOG_DEBUG to CF_LOG_WARN
       to log's function, CF_LOG_ERROR to fail create(). (2.15, D-332) */
    bool missing(const char* what, int level) {
        return b_ && cf_builder_missing(b_, what, level) != CF_FALSE;
    }
    /* What answers for a required key that no source gives. `user` must outlive
       create(); an exception must not leave `fn`. */
    bool ask(cf_ask_fn fn, void* user = 0) {
        return b_ && cf_builder_ask(b_, fn, user) != CF_FALSE;
    }

    /* Consumes the builder either way, so there is one release path
       and no way to leak. */
    Config create() {
        Error      e;
        cf_config* c = cf_builder_create(b_, e.raw());
        b_           = 0;
        return Config(c, e);
    }

    /* The C builder, handed over uncreated: what a cf_live build
       function returns (Live). This one is empty afterwards. */
    cf_builder* release() {
        cf_builder* b = b_;
        b_            = 0;
        return b;
    }

  private:
#if !CF_CPP11
    Builder(const Builder&);
    Builder& operator=(const Builder&);
#else
    template <class F>
    static bool decode_text(F& fn, const std::string& text, std::string& out,
                            std::string& why) {
#if CF_CPP_EXCEPTIONS
        try {
            return fn(text, out, why);
        } catch (...) {
            why = "its decoder threw an exception";
            return false;
        }
#else
        return fn(text, out, why);
#endif
    }

    /* Called from C, whose frames no exception may pass. */
    template <class F>
    static cf_bool decode_with(const char* text, size_t n, char* out, size_t cap,
                               size_t* need, void* user, char* why, size_t whycap) {
        std::string made;
        std::string said;

        if (!decode_text(*static_cast<F*>(user), std::string(text, n), made, said)) {
            cf_fmt(why, whycap, "%s", said.c_str());
            return CF_FALSE;
        }
        *need = made.size();
        if (made.size() <= cap && !made.empty()) {
            std::memcpy(out, made.data(), made.size());
        }
        return CF_TRUE;
    }
#endif
    cf_builder* b_;
};

inline Config app(const char* name, int argc, char* const* argv) {
    return Builder(name, argc, argv).create();
}

/* ------------------------------------------------------------------ *
 * Binding
 *
 * A plain struct of the program's own, filled from a configuration and
 * read as settings.server.port - the dot belongs to the program, which
 * C++ cannot add to cf::Config itself. Each field is written once, with
 * its key and default, and the same list defines the contract:
 *
 *     struct Server   { std::string host; int port; };
 *     struct Settings { Server server; bool tls; };
 *
 *     cf::Binding<Settings> bind;
 *     bind.field("server.host", &Settings::server, &Server::host, "0.0.0.0")
 *         .field("server.port", &Settings::server, &Server::port, 8080, 1, 65535)
 *         .field("tls.enabled", &Settings::tls, false);
 *     cf::Config cfg = cf::Builder(...).define(bind).create();
 *     Settings settings = bind.read(cfg);
 *
 * Not copyable, as a list of owned fields in C++03; keep one where the
 * struct is declared and share it by reference.
 * ------------------------------------------------------------------ */

template <typename S> class Binding {
  public:
    Binding() {
    }
    ~Binding() {
        for (size_t i = 0; i < f_.size(); ++i) {
            delete f_[i];
        }
    }

    template <typename M>
    Binding& field(const char* key, M S::* m, typename detail::same<M>::type dflt = M(),
                   unsigned flags = 0) {
        return add(new Direct<M>(Key<M>(key, dflt, flags), m));
    }

    template <typename M>
    Binding& field(const char* key, M S::* m, typename detail::same<M>::type dflt,
                   typename detail::same<M>::type lo, typename detail::same<M>::type hi,
                   unsigned flags = 0) {
        return add(new Direct<M>(Key<M>(key, dflt, lo, hi, flags), m));
    }

    /* A field of a struct inside S: settings.server.port. */
    template <typename N, typename M>
    Binding& field(const char* key, N S::* outer, M N::* inner,
                   typename detail::same<M>::type dflt = M(), unsigned flags = 0) {
        return add(new Nested<N, M>(Key<M>(key, dflt, flags), outer, inner));
    }

    template <typename N, typename M>
    Binding& field(const char* key, N S::* outer, M N::* inner,
                   typename detail::same<M>::type dflt,
                   typename detail::same<M>::type lo, typename detail::same<M>::type hi,
                   unsigned flags = 0) {
        return add(new Nested<N, M>(Key<M>(key, dflt, lo, hi, flags), outer, inner));
    }

    /* Every field read from `c`; a field the configuration lacks keeps
       its declared default. */
    void read(const Config& c, S& out) const {
        for (size_t i = 0; i < f_.size(); ++i) {
            f_[i]->read(c, out);
        }
    }
    S read(const Config& c) const {
        S out = S();
        read(c, out);
        return out;
    }

    size_t size() const {
        return f_.size();
    }

    /* Builder::define(binding) calls this. */
    void defineInto(cf_builder* b) const {
        for (size_t i = 0; i < f_.size(); ++i) {
            f_[i]->define(b);
        }
    }

  private:
    Binding(const Binding&);
    Binding& operator=(const Binding&);

    struct Field {
        virtual ~Field() {
        }
        virtual void define(cf_builder* b) const         = 0;
        virtual void read(const Config& c, S& out) const = 0;
    };
    template <typename M> struct Direct : Field {
        Direct(const Key<M>& k, M S::* m) : k_(k), m_(m) {
        }
        void define(cf_builder* b) const {
            detail::define_key(b, k_);
        }
        void read(const Config& c, S& out) const {
            out.*m_ = c.get(k_);
        }
        Key<M> k_;
        M S::* m_;
    };
    template <typename N, typename M> struct Nested : Field {
        Nested(const Key<M>& k, N S::* o, M N::* i) : k_(k), o_(o), i_(i) {
        }
        void define(cf_builder* b) const {
            detail::define_key(b, k_);
        }
        void read(const Config& c, S& out) const {
            (out.*o_).*i_ = c.get(k_);
        }
        Key<M> k_;
        N S::* o_;
        M N::* i_;
    };

    Binding& add(Field* f) {
        f_.push_back(f);
        return *this;
    }

    std::vector<Field*> f_;
};

/* ------------------------------------------------------------------ *
 * Watcher
 *
 * The handle an event loop waits on (cf_watcher), owned and closed by
 * the destructor. Not copyable: it holds a kernel object, and two
 * owners of one descriptor is a double close. C++03 has no move, so it
 * lives where it is made and is passed by reference.
 *
 * A wake-up means "ask now": drain, then ask Config::changed().
 * ------------------------------------------------------------------ */

class Watcher {
  public:
    explicit Watcher(const Config& c, const cf_allocator* a = 0)
        : err_(), w_(cf_watcher_open(c.raw(), a, err_.raw())) {
    }
    ~Watcher() {
        cf_watcher_close(w_);
    }
#if CF_CPP11
    /* Movable from C++11: the descriptor has one owner, the one it was
       moved to. */
    Watcher(Watcher&& o) noexcept : err_(o.err_), w_(o.w_) {
        o.w_ = 0;
    }
    Watcher& operator=(Watcher&& o) noexcept {
        if (this != &o) {
            cf_watcher_close(w_);
            err_ = o.err_;
            w_   = o.w_;
            o.w_ = 0;
        }
        return *this;
    }
    Watcher(const Watcher&)            = delete;
    Watcher& operator=(const Watcher&) = delete;
#endif

    bool valid() const {
        return w_ != 0;
    }
    const Error& error() const {
        return err_;
    }

    int fd() const {
        return cf_watcher_fd(w_);
    }
    void* handle() const {
        return cf_watcher_handle(w_);
    }
    bool drain() {
        return cf_watcher_drain(w_) != CF_FALSE;
    }

    /* 1 woken and drained, 0 timed out, -1 failed. */
    int wait(long timeoutMs) {
        return cf_watcher_wait(w_, timeoutMs);
    }

  private:
#if !CF_CPP11
    Watcher(const Watcher&);
    Watcher& operator=(const Watcher&);
#endif
    Error       err_; /* before w_: the constructor writes into it */
    cf_watcher* w_;
};

/* ------------------------------------------------------------------ *
 * Live
 *
 * A configuration that reloads (cf_live.h): get() on any thread, the
 * rest on the one that drives the reloads.
 *
 *     static cf_builder* build(void*)
 *     {
 *         return cf::Builder("myapp", 0, 0)
 *             .defineInt("server.port", 8080, 1, 65535, CF_RESTART)
 *             .release();
 *     }
 *
 *     cf::Live live(CF_LIVE_AUTO, build);
 *     cf::Config cfg = live.get();     // one request, one snapshot
 *     live.poll();                     // in the loop
 *
 * Under C++11 the build may be any callable returning a cf::Builder,
 * and the check any callable with cf_live_check_fn's arguments.
 * ------------------------------------------------------------------ */

class LiveReader;

class Live {
  public:
    Live(cf_live_mode mode, cf_live_build_fn build, void* user = 0,
         cf_live_check_fn check = 0, const cf_allocator* a = 0)
        : err_(), l_(cf_live_open(mode, build, check, user, a, err_.raw()))
#if CF_CPP11
          ,
          fn_(nullptr)
#endif
    {
    }
    /* Every setting, probation and the log among them: start from
       CF_LIVE_OPTIONS_INIT. */
    explicit Live(const cf_live_options& o)
        : err_(), l_(cf_live_open_with(&o, err_.raw()))
#if CF_CPP11
          ,
          fn_(nullptr)
#endif
    {
    }
#if CF_CPP11
    using BuildFn = std::function<Builder()>;
    using CheckFn = std::function<bool(const cf_config*, const cf_config*, cf_error*)>;

    Live(cf_live_mode mode, BuildFn build, CheckFn check = nullptr)
        : err_(), l_(0), fn_(new Fns{std::move(build), std::move(check)}) {
        l_ =
            cf_live_open(mode, &Live::trampoline, fn_->check ? &Live::checker : nullptr,
                         fn_, nullptr, err_.raw());
    }
    Live(Live&& o) noexcept : err_(o.err_), l_(o.l_), fn_(o.fn_) {
        o.l_  = 0;
        o.fn_ = nullptr;
    }
    Live& operator=(Live&&)      = delete;
    Live(const Live&)            = delete;
    Live& operator=(const Live&) = delete;
#endif
    ~Live() {
        cf_live_close(l_);
#if CF_CPP11
        delete fn_;
#endif
    }

    bool valid() const {
        return l_ != 0;
    }
    const Error& error() const {
        return err_;
    }

    /* The current snapshot; any thread. */
    Config get() const {
        return Config(cf_live_get(l_), Error());
    }

    cf_live_result poll(Error* e = 0) {
        return cf_live_poll(l_, out(e));
    }
    cf_live_result reload(Error* e = 0) {
        return cf_live_reload(l_, out(e));
    }
    cf_live_result wait(long timeoutMs, Error* e = 0) {
        return cf_live_wait(l_, timeoutMs, out(e));
    }
    cf_live_result approve(Error* e = 0) {
        return cf_live_approve(l_, out(e));
    }
    void reject() {
        cf_live_reject(l_);
    }

    /* Probation (cf_live.h): back to the snapshot before the last swap,
       or keep the one readers have. */
    cf_live_result rollback(const char* reason = 0, Error* e = 0) {
        return cf_live_rollback(l_, reason, out(e));
    }
    bool confirm() {
        return cf_live_confirm(l_) != 0;
    }

    /* The snapshot waiting for approval; invalid when none is. */
    Config pending() const {
        cf_config* p = const_cast<cf_config*>(cf_live_pending(l_));
        cf_config_ref(p);
        return Config(p, Error());
    }

    cf_u64 generation() const {
        return cf_live_generation(l_);
    }

#if CF_CPP11
    /* A worker's reader (cf_live_reader, 2.7): see LiveReader. */
    LiveReader reader();
#endif

    /* What a health page says (cf_live_status); any thread. */
    cf_live_status status() const {
        cf_live_status s;
        s.size = sizeof s;
        if (!cf_live_status_get(l_, &s)) {
            s.generation = s.reloads = s.failures = 0;
            s.last                                = CF_LIVE_FAILED;
            s.pending                             = CF_FALSE;
            s.rollbacks                           = 0;
            s.probation                           = CF_FALSE;
        }
        return s;
    }

    /* Why the last reload failed; an Error whose code is CF_OK when none
       has. Any thread. */
    Error lastError() const {
        Error e;
        (void)cf_live_last_error(l_, e.raw());
        return e;
    }

    /* The CF_RESTART keys waiting for a restart, a line each. */
    std::string restarts() const {
        size_t n = cf_live_restarts(l_, 0, 0);
        if (n == 0) {
            return std::string();
        }
        std::string s(n, '\0');
        cf_live_restarts(l_, &s[0], n + 1);
        return s;
    }

  private:
    friend class LiveReader;
#if !CF_CPP11
    Live(const Live&);
    Live& operator=(const Live&);
#endif
    cf_error* out(Error* e) {
        return (e != 0) ? e->raw() : err_.raw();
    }

    Error    err_;
    cf_live* l_;
#if CF_CPP11
    struct Fns {
        BuildFn build;
        CheckFn check;
    };
    /* Called from C: an exception must not unwind through cf_live's frames,
       which is undefined behaviour. A build that throws is a build that
       failed, as a NULL builder is; a check that throws refuses, saying
       what was thrown. */
    static cf_builder* trampoline(void* user) noexcept {
#if CF_CPP_EXCEPTIONS
        try {
            return static_cast<Fns*>(user)->build().release();
        } catch (...) {
            return nullptr;
        }
#else
        return static_cast<Fns*>(user)->build().release();
#endif
    }
    static cf_bool checker(void* user, const cf_config* running, const cf_config* next,
                           cf_error* err) noexcept {
#if CF_CPP_EXCEPTIONS
        try {
            return static_cast<Fns*>(user)->check(running, next, err) ? CF_TRUE
                                                                      : CF_FALSE;
        } catch (const std::exception& x) {
            return cf_error_set(err, CF_E_POLICY, nullptr, nullptr,
                                "the check threw: %s", x.what());
        } catch (...) {
            return cf_error_set(err, CF_E_POLICY, nullptr, nullptr,
                                "the check threw an exception");
        }
#else
        return static_cast<Fns*>(user)->check(running, next, err) ? CF_TRUE : CF_FALSE;
#endif
    }
    Fns* fn_;
#endif
};

/* A worker's handle on a Live (cf_live_reader, 2.7, D-193): it caches
   the snapshot it was last given, so that get() writes no shared memory
   while nothing was swapped. One thread uses a reader at a time; give
   each worker its own, and destroy it before the Live. get() returns
   the snapshot borrowed: valid until the next get(), release() or the
   reader's end, and not to be freed (there is no non-owning Config, so
   it is the C pointer, read with the C functions or Config's own). */
class LiveReader {
  public:
    explicit LiveReader(Live& live)
        : err_(), r_(cf_live_reader_open(live.l_, err_.raw())) {
    }
#if CF_CPP11
    LiveReader(LiveReader&& o) noexcept : err_(o.err_), r_(o.r_) {
        o.r_ = nullptr;
    }
    LiveReader& operator=(LiveReader&&)      = delete;
    LiveReader(const LiveReader&)            = delete;
    LiveReader& operator=(const LiveReader&) = delete;
#endif
    ~LiveReader() {
        cf_live_reader_close(r_);
    }

    bool valid() const {
        return r_ != 0;
    }
    const Error& error() const {
        return err_;
    }

    /* The current snapshot, borrowed (above); 0 for an invalid reader. */
    const cf_config* get() {
        return cf_live_reader_get(r_);
    }
    /* The generation of the snapshot held; 0 before a get. */
    cf_u64 generation() const {
        return cf_live_reader_generation(r_);
    }
    /* Drops the held snapshot, for a worker going idle. */
    void release() {
        cf_live_reader_release(r_);
    }

  private:
#if !CF_CPP11
    LiveReader(const LiveReader&);
    LiveReader& operator=(const LiveReader&);
#endif
    Error           err_;
    cf_live_reader* r_;
};

#if CF_CPP11
inline LiveReader Live::reader() {
    return LiveReader(*this);
}
#endif

} /* namespace configforge */

/* ================================================================== *
 * C++11: the program's own struct, filled in one call (D-256).
 *
 *     enum class Level { debug, info, warn };
 *     CF_ENUM(Level, (debug), (info), (warn, "warning"))
 *
 *     struct Server {
 *         std::string          host;
 *         std::uint16_t        port;
 *         std::chrono::seconds timeout;
 *     };
 *     CF_FIELDS(Server, (host, "0.0.0.0"), (port, 8080, 1, 65535),
 *               (timeout, std::chrono::seconds(30)))
 *
 *     struct Settings {
 *         std::string           token;
 *         Server                server;
 *         Level                 level;
 *         std::optional<int>    workers;
 *         std::vector<int>      ports;
 *     };
 *     CF_FIELDS(Settings, (token, cf::secret), (server), (level, Level::info),
 *               (workers, cf::in(1, 64)), (ports, cf::list(80, 443)))
 *
 *     Settings s = cf::load<Settings>("myapp", argc, argv);
 *
 * CF_FIELDS stands beside the struct, in its namespace, and names each
 * member once: its default, its range, then what else there is to say of
 * it. The key is the member's name, and a member whose struct has a
 * CF_FIELDS of its own is a section: server.port. A member with no
 * default is required; a std::optional is empty when unset, and a
 * default makes it hold one.
 *
 *     (port, 8080, 1, 65535)       the default and the range
 *     (port, cf::in(1, 65535))     a range, and no default: required
 *     (port, cf::own, 1, 65535)    the default is the struct's own (int port = 8080;)
 *     (token, cf::secret)          no message or report shows it
 *     (mode, "r", cf::among("r", "w"))
 *     (port, 8080, cf::key("listen"), cf::doc("The port to listen on"),
 *      cf::flags(CF_RESTART))
 *     (port, 8080, cf::env("PORT"))  the variable PORT gives it too
 *     (port, 8080, cf::alias("p"))  and the option -p
 *     (verbose, 0, cf::alias("v"), cf::counted)  -vvv is 3
 *     (files, cf::argument)         the arguments without a dash
 *     (dump, false, cf::hidden)     not in the usage
 *     (server, cf::doc("Where it listens"))  a section: a line over its keys
 *     (url, cf::format(CF_FORMAT_URI))  a text, or each of a list, of a format
 *     (block, 4096, cf::step(512))  a multiple of 512, and so each of a list
 *
 * A member is a bool, an integer, a float or a double, a std::string, an
 * enumeration with CF_ENUM, a std::chrono::duration ("1m30s", or a number
 * of milliseconds), any type that is made from a std::string, as
 * std::filesystem::path is (what its constructor throws is the refusal),
 * or a std::vector or std::optional of one of them.
 *
 * A std::vector of a struct with a CF_FIELDS is a list of tables, [[server]]
 * in TOML, and each has the struct's contract. Its one default is cf::own, an
 * empty one; its range is how many there may be:
 *
 *     (servers, cf::in(1, 8))      (mirrors, cf::own)
 *
 * A std::map or std::unordered_map from std::string is a map whose names the
 * user picks, [server.alpha] and [server.beta]: of a struct with a CF_FIELDS,
 * or of values, `labels = {a = "x"}`. It takes cf::own, which is empty, and
 * cf::key; one of values also cf::in, cf::doc and what else a value takes.
 *
 * A value is refused by the contract, before the struct is read, with the
 * file and the line it is in; an integer has at least its type's range.
 *
 * A compiler with C++26's reflection needs neither macro: a struct is its public
 * members and an enumeration its enumerators, each under its own name, and
 * what CF_FIELDS says of a member is an annotation of it:
 *
 *     struct Server {
 *         std::string                      host = "0.0.0.0";
 *         [[=cf::in(1, 65535)]] int        port = 8080;
 *         [[=cf::secret]] std::string      token;
 *     };
 * ================================================================== */

#if CF_CPP11
#include <cstdint>
#include <exception>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>
#if CF_CPP_REFLECTION
#include <meta>
#endif

/* CF_PP_EACH_(M, (a), (b, c)): M (a) M (b, c), for up to 64 of them. The extra
   expansion is MSVC's: its older preprocessor hands __VA_ARGS__ on as one. */
/* clang-format off */
#define CF_PP_X_(x) x
#define CF_PP_E1_(M, x) M x
#define CF_PP_E2_(M, x, ...) M x CF_PP_X_(CF_PP_E1_(M, __VA_ARGS__))
#define CF_PP_E3_(M, x, ...) M x CF_PP_X_(CF_PP_E2_(M, __VA_ARGS__))
#define CF_PP_E4_(M, x, ...) M x CF_PP_X_(CF_PP_E3_(M, __VA_ARGS__))
#define CF_PP_E5_(M, x, ...) M x CF_PP_X_(CF_PP_E4_(M, __VA_ARGS__))
#define CF_PP_E6_(M, x, ...) M x CF_PP_X_(CF_PP_E5_(M, __VA_ARGS__))
#define CF_PP_E7_(M, x, ...) M x CF_PP_X_(CF_PP_E6_(M, __VA_ARGS__))
#define CF_PP_E8_(M, x, ...) M x CF_PP_X_(CF_PP_E7_(M, __VA_ARGS__))
#define CF_PP_E9_(M, x, ...) M x CF_PP_X_(CF_PP_E8_(M, __VA_ARGS__))
#define CF_PP_E10_(M, x, ...) M x CF_PP_X_(CF_PP_E9_(M, __VA_ARGS__))
#define CF_PP_E11_(M, x, ...) M x CF_PP_X_(CF_PP_E10_(M, __VA_ARGS__))
#define CF_PP_E12_(M, x, ...) M x CF_PP_X_(CF_PP_E11_(M, __VA_ARGS__))
#define CF_PP_E13_(M, x, ...) M x CF_PP_X_(CF_PP_E12_(M, __VA_ARGS__))
#define CF_PP_E14_(M, x, ...) M x CF_PP_X_(CF_PP_E13_(M, __VA_ARGS__))
#define CF_PP_E15_(M, x, ...) M x CF_PP_X_(CF_PP_E14_(M, __VA_ARGS__))
#define CF_PP_E16_(M, x, ...) M x CF_PP_X_(CF_PP_E15_(M, __VA_ARGS__))
#define CF_PP_E17_(M, x, ...) M x CF_PP_X_(CF_PP_E16_(M, __VA_ARGS__))
#define CF_PP_E18_(M, x, ...) M x CF_PP_X_(CF_PP_E17_(M, __VA_ARGS__))
#define CF_PP_E19_(M, x, ...) M x CF_PP_X_(CF_PP_E18_(M, __VA_ARGS__))
#define CF_PP_E20_(M, x, ...) M x CF_PP_X_(CF_PP_E19_(M, __VA_ARGS__))
#define CF_PP_E21_(M, x, ...) M x CF_PP_X_(CF_PP_E20_(M, __VA_ARGS__))
#define CF_PP_E22_(M, x, ...) M x CF_PP_X_(CF_PP_E21_(M, __VA_ARGS__))
#define CF_PP_E23_(M, x, ...) M x CF_PP_X_(CF_PP_E22_(M, __VA_ARGS__))
#define CF_PP_E24_(M, x, ...) M x CF_PP_X_(CF_PP_E23_(M, __VA_ARGS__))
#define CF_PP_E25_(M, x, ...) M x CF_PP_X_(CF_PP_E24_(M, __VA_ARGS__))
#define CF_PP_E26_(M, x, ...) M x CF_PP_X_(CF_PP_E25_(M, __VA_ARGS__))
#define CF_PP_E27_(M, x, ...) M x CF_PP_X_(CF_PP_E26_(M, __VA_ARGS__))
#define CF_PP_E28_(M, x, ...) M x CF_PP_X_(CF_PP_E27_(M, __VA_ARGS__))
#define CF_PP_E29_(M, x, ...) M x CF_PP_X_(CF_PP_E28_(M, __VA_ARGS__))
#define CF_PP_E30_(M, x, ...) M x CF_PP_X_(CF_PP_E29_(M, __VA_ARGS__))
#define CF_PP_E31_(M, x, ...) M x CF_PP_X_(CF_PP_E30_(M, __VA_ARGS__))
#define CF_PP_E32_(M, x, ...) M x CF_PP_X_(CF_PP_E31_(M, __VA_ARGS__))
#define CF_PP_E33_(M, x, ...) M x CF_PP_X_(CF_PP_E32_(M, __VA_ARGS__))
#define CF_PP_E34_(M, x, ...) M x CF_PP_X_(CF_PP_E33_(M, __VA_ARGS__))
#define CF_PP_E35_(M, x, ...) M x CF_PP_X_(CF_PP_E34_(M, __VA_ARGS__))
#define CF_PP_E36_(M, x, ...) M x CF_PP_X_(CF_PP_E35_(M, __VA_ARGS__))
#define CF_PP_E37_(M, x, ...) M x CF_PP_X_(CF_PP_E36_(M, __VA_ARGS__))
#define CF_PP_E38_(M, x, ...) M x CF_PP_X_(CF_PP_E37_(M, __VA_ARGS__))
#define CF_PP_E39_(M, x, ...) M x CF_PP_X_(CF_PP_E38_(M, __VA_ARGS__))
#define CF_PP_E40_(M, x, ...) M x CF_PP_X_(CF_PP_E39_(M, __VA_ARGS__))
#define CF_PP_E41_(M, x, ...) M x CF_PP_X_(CF_PP_E40_(M, __VA_ARGS__))
#define CF_PP_E42_(M, x, ...) M x CF_PP_X_(CF_PP_E41_(M, __VA_ARGS__))
#define CF_PP_E43_(M, x, ...) M x CF_PP_X_(CF_PP_E42_(M, __VA_ARGS__))
#define CF_PP_E44_(M, x, ...) M x CF_PP_X_(CF_PP_E43_(M, __VA_ARGS__))
#define CF_PP_E45_(M, x, ...) M x CF_PP_X_(CF_PP_E44_(M, __VA_ARGS__))
#define CF_PP_E46_(M, x, ...) M x CF_PP_X_(CF_PP_E45_(M, __VA_ARGS__))
#define CF_PP_E47_(M, x, ...) M x CF_PP_X_(CF_PP_E46_(M, __VA_ARGS__))
#define CF_PP_E48_(M, x, ...) M x CF_PP_X_(CF_PP_E47_(M, __VA_ARGS__))
#define CF_PP_E49_(M, x, ...) M x CF_PP_X_(CF_PP_E48_(M, __VA_ARGS__))
#define CF_PP_E50_(M, x, ...) M x CF_PP_X_(CF_PP_E49_(M, __VA_ARGS__))
#define CF_PP_E51_(M, x, ...) M x CF_PP_X_(CF_PP_E50_(M, __VA_ARGS__))
#define CF_PP_E52_(M, x, ...) M x CF_PP_X_(CF_PP_E51_(M, __VA_ARGS__))
#define CF_PP_E53_(M, x, ...) M x CF_PP_X_(CF_PP_E52_(M, __VA_ARGS__))
#define CF_PP_E54_(M, x, ...) M x CF_PP_X_(CF_PP_E53_(M, __VA_ARGS__))
#define CF_PP_E55_(M, x, ...) M x CF_PP_X_(CF_PP_E54_(M, __VA_ARGS__))
#define CF_PP_E56_(M, x, ...) M x CF_PP_X_(CF_PP_E55_(M, __VA_ARGS__))
#define CF_PP_E57_(M, x, ...) M x CF_PP_X_(CF_PP_E56_(M, __VA_ARGS__))
#define CF_PP_E58_(M, x, ...) M x CF_PP_X_(CF_PP_E57_(M, __VA_ARGS__))
#define CF_PP_E59_(M, x, ...) M x CF_PP_X_(CF_PP_E58_(M, __VA_ARGS__))
#define CF_PP_E60_(M, x, ...) M x CF_PP_X_(CF_PP_E59_(M, __VA_ARGS__))
#define CF_PP_E61_(M, x, ...) M x CF_PP_X_(CF_PP_E60_(M, __VA_ARGS__))
#define CF_PP_E62_(M, x, ...) M x CF_PP_X_(CF_PP_E61_(M, __VA_ARGS__))
#define CF_PP_E63_(M, x, ...) M x CF_PP_X_(CF_PP_E62_(M, __VA_ARGS__))
#define CF_PP_E64_(M, x, ...) M x CF_PP_X_(CF_PP_E63_(M, __VA_ARGS__))
#define CF_PP_PICK_(_1, _2, _3, _4, _5, _6, _7, _8, _9, _10, _11, _12, _13, _14, \
    _15, _16, _17, _18, _19, _20, _21, _22, _23, _24, _25, _26, _27, _28, _29, _30, \
    _31, _32, _33, _34, _35, _36, _37, _38, _39, _40, _41, _42, _43, _44, _45, _46, \
    _47, _48, _49, _50, _51, _52, _53, _54, _55, _56, _57, _58, _59, _60, _61, _62, \
    _63, _64, n, ...) n
#define CF_PP_EACH_(M, ...) \
    CF_PP_X_(CF_PP_PICK_(__VA_ARGS__, CF_PP_E64_, CF_PP_E63_, CF_PP_E62_, \
    CF_PP_E61_, CF_PP_E60_, CF_PP_E59_, CF_PP_E58_, CF_PP_E57_, CF_PP_E56_, \
    CF_PP_E55_, CF_PP_E54_, CF_PP_E53_, CF_PP_E52_, CF_PP_E51_, CF_PP_E50_, \
    CF_PP_E49_, CF_PP_E48_, CF_PP_E47_, CF_PP_E46_, CF_PP_E45_, CF_PP_E44_, \
    CF_PP_E43_, CF_PP_E42_, CF_PP_E41_, CF_PP_E40_, CF_PP_E39_, CF_PP_E38_, \
    CF_PP_E37_, CF_PP_E36_, CF_PP_E35_, CF_PP_E34_, CF_PP_E33_, CF_PP_E32_, \
    CF_PP_E31_, CF_PP_E30_, CF_PP_E29_, CF_PP_E28_, CF_PP_E27_, CF_PP_E26_, \
    CF_PP_E25_, CF_PP_E24_, CF_PP_E23_, CF_PP_E22_, CF_PP_E21_, CF_PP_E20_, \
    CF_PP_E19_, CF_PP_E18_, CF_PP_E17_, CF_PP_E16_, CF_PP_E15_, CF_PP_E14_, \
    CF_PP_E13_, CF_PP_E12_, CF_PP_E11_, CF_PP_E10_, CF_PP_E9_, CF_PP_E8_, CF_PP_E7_, \
    CF_PP_E6_, CF_PP_E5_, CF_PP_E4_, CF_PP_E3_, CF_PP_E2_, CF_PP_E1_, \
    0)(M, __VA_ARGS__))
/* clang-format on */
#define CF_PP_FIELD_(...) cf_v_.field(#__VA_ARGS__, &cf_s_::__VA_ARGS__);
#define CF_PP_NAME_(...) cf_v_.name(#__VA_ARGS__, cf_s_::__VA_ARGS__);

/* The members of the struct S that are read: at most 64. */
#define CF_FIELDS(S, ...)                                                              \
    template <typename CfV_> void cf_fields(CfV_& cf_v_, const S*) {                   \
        typedef S cf_s_;                                                               \
        CF_PP_X_(CF_PP_EACH_(CF_PP_FIELD_, __VA_ARGS__))                               \
    }

/* The enumerators of E that a value can be, each by its own name or by the text
   after it: at most 64. */
#define CF_ENUM(E, ...)                                                                \
    template <typename CfV_> void cf_enum(CfV_& cf_v_, const E*) {                     \
        typedef E cf_s_;                                                               \
        CF_PP_X_(CF_PP_EACH_(CF_PP_NAME_, __VA_ARGS__))                                \
    }

namespace configforge {

/* What load throws: an Error, and a std::exception whose what() is the
   message. */
class Refused : public Error, public std::exception {
  public:
    explicit Refused(const Error& e) : Error(e) {
    }
    const char* what() const noexcept override {
        return message();
    }
};

namespace detail {
struct flags_t {
    unsigned bits;
};
struct key_t {
    const char* name;
};
struct env_t {
    const char* name;
};
struct alias_t {
    const char* name;
};
struct argument_t {
    int unused;
};
struct doc_t {
    const char* text;
};
struct format_t {
    cf_text_format is;
};
struct step_t {
    cf_i64 by;
};
struct own_t {
    int unused;
};
} /* namespace detail */

/* What a field says of its key beside its default. */
constexpr detail::flags_t secret = {CF_SENSITIVE};
constexpr detail::own_t   own    = {0};
/* Of an int: -vvv is 3. And the next argument without a dash gives the member, or a
   std::vector all that are left (2.9, D-295). */
constexpr detail::flags_t counted = {CF_COUNTED};
/* Of a text with cf::among or an enumeration: the program's command, each with a table
   of its name (2.9, D-296). */
constexpr detail::flags_t command = {CF_COMMAND};
/* In no usage, sample or completion (2.9, D-303). */
constexpr detail::flags_t hidden = {CF_HIDDEN};
/* A document may have a null here, which says nothing: the sources below and the
   default count (2.9, D-304). A std::optional has it of itself. */
constexpr detail::flags_t nullable = {CF_NULLABLE};
/* The name says that it is a secret, and it is none (2.15, D-329). */
constexpr detail::flags_t    not_secret = {CF_NOT_SECRET};
constexpr detail::argument_t argument   = {0};

constexpr detail::flags_t flags(unsigned bits) {
    return detail::flags_t{bits};
}
constexpr detail::key_t key(const char* name) {
    return detail::key_t{name};
}
/* A variable that also gives the member, by its whole name: "PORT" (2.8, D-285). As
   often as it has names; the first that is set wins. */
constexpr detail::env_t env(const char* name) {
    return detail::env_t{name};
}
/* One more option for the member, without dashes: "p" is -p (2.9, D-295). */
constexpr detail::alias_t alias(const char* name) {
    return detail::alias_t{name};
}
constexpr detail::doc_t doc(const char* text) {
    return detail::doc_t{text};
}
/* What a text has to be: an address, a URI, a date (2.8, D-288). */
constexpr detail::format_t format(cf_text_format is) {
    return detail::format_t{is};
}
/* What a whole number is a multiple of (2.8, D-289); of a duration, in its own unit.
   A list whose values differ has cf::flags(CF_UNIQUE). */
constexpr detail::step_t step(cf_i64 by) {
    return detail::step_t{by};
}

namespace detail {
template <typename A, typename B> struct in_t {
    A lo;
    B hi;
};
struct among_t {
    std::vector<std::string> texts;
};
template <typename T> struct list_t {
    std::vector<T> items;
};

/* "abc" in a list is kept as a const char*. */
template <typename T> struct listed {
    typedef typename std::decay<const T&>::type type;
};
} /* namespace detail */

template <typename A, typename B> constexpr detail::in_t<A, B> in(A lo, B hi) {
    return detail::in_t<A, B>{lo, hi};
}
template <typename... T> detail::among_t among(const T&... texts) {
    return detail::among_t{std::vector<std::string>{std::string(texts)...}};
}
template <typename T, typename... R>
detail::list_t<typename detail::listed<T>::type> list(const T& first,
                                                      const R&... rest) {
    return detail::list_t<typename detail::listed<T>::type>{{first, rest...}};
}

namespace detail {

template <typename...> struct voided {
    typedef void type;
};
template <typename> struct never : std::false_type {};

struct probe {
    template <typename... A> void field(const A&...);
    template <typename... A> void name(const A&...);
};

template <typename T, typename = void> struct lists_fields : std::false_type {};
template <typename T>
struct lists_fields<T, typename voided<decltype(cf_fields(
                           std::declval<probe&>(), std::declval<const T*>()))>::type>
    : std::true_type {};

template <typename T, typename = void> struct lists_names : std::false_type {};
template <typename T>
struct lists_names<T, typename voided<decltype(cf_enum(
                          std::declval<probe&>(), std::declval<const T*>()))>::type>
    : std::true_type {};

#if CF_CPP_REFLECTION
/* clang-format off */
/* Without a CF_FIELDS a struct is its public members, in their order: each has
   the default the struct gives it, and what cf::secret, cf::in(1, 64) and
   cf::flags say as annotations. Without a CF_ENUM an enumeration is its
   enumerators by name. */
template <typename T>
struct has_fields
    : std::bool_constant<lists_fields<T>::value ||
                         (std::is_class_v<T> && std::is_aggregate_v<T>)> {};
template <typename T>
struct has_names
    : std::bool_constant<lists_names<T>::value || std::is_enum_v<T>> {};

template <typename T> struct is_note : std::false_type {};
template <> struct is_note<flags_t> : std::true_type {};
template <> struct is_note<key_t> : std::true_type {};
template <> struct is_note<doc_t> : std::true_type {};
template <typename A, typename B> struct is_note<in_t<A, B>> : std::true_type {};

/* An annotation of the member as what cf_fields would hand over; another
   library's says nothing here. */
template <std::meta::info A> consteval auto note() {
    typedef typename [:std::meta::remove_const(std::meta::type_of(A)):] type;
    if constexpr (is_note<type>::value) {
        return std::meta::extract<type>(A);
    } else {
        return flags_t{0u};
    }
}

template <std::meta::info M, typename V, size_t... I>
void reflect_field(V& v, std::index_sequence<I...>) {
    static constexpr const char* name =
        std::define_static_string(std::meta::identifier_of(M));
    static constexpr auto notes =
        std::define_static_array(std::meta::annotations_of(M));
    if constexpr (std::meta::has_default_member_initializer(M) &&
                  !has_fields<typename [:std::meta::type_of(M):]>::value) {
        v.field(name, &[:M:], own, note<notes[I]>()...);
    } else {
        v.field(name, &[:M:], note<notes[I]>()...);
    }
}
template <typename S, typename V> void each_field(V& v) {
    if constexpr (lists_fields<S>::value) {
        cf_fields(v, static_cast<const S*>(nullptr));
    } else {
        template for (constexpr auto m :
                      std::define_static_array(std::meta::nonstatic_data_members_of(
                          ^^S, std::meta::access_context::unprivileged()))) {
            reflect_field<m>(v, std::make_index_sequence<
                                    std::meta::annotations_of(m).size()>());
        }
    }
}
template <typename E, typename V> void each_name(V& v) {
    if constexpr (lists_names<E>::value) {
        cf_enum(v, static_cast<const E*>(nullptr));
    } else {
        template for (constexpr auto e :
                      std::define_static_array(std::meta::enumerators_of(^^E))) {
            v.name(std::define_static_string(std::meta::identifier_of(e)), [:e:]);
        }
    }
}
/* clang-format on */
#else
template <typename T> struct has_fields : lists_fields<T> {};
template <typename T> struct has_names : lists_names<T> {};

template <typename S, typename V> void each_field(V& v) {
    cf_fields(v, static_cast<const S*>(nullptr));
}
template <typename E, typename V> void each_name(V& v) {
    cf_enum(v, static_cast<const E*>(nullptr));
}
#endif

/* A duration by what it has, so that <chrono> is the program's to include. */
template <typename T, typename = void> struct is_duration : std::false_type {};
template <typename T>
struct is_duration<T, typename voided<typename T::rep, typename T::period,
                                      decltype(std::declval<const T&>().count())>::type>
    : std::true_type {};

/* std::filesystem::path likewise, by its u8string(). */
template <typename T, typename = void> struct is_path : std::false_type {};
template <typename T>
struct is_path<T, typename voided<typename T::string_type,
                                  decltype(std::declval<const T&>().u8string())>::type>
    : std::true_type {};

/* A value of the contract, with the text it may point to. */
struct stored {
    cf_value    v;
    std::string text;

    void set_int(cf_i64 i) {
        cf_value_int(&v, i);
    }
    bool set_text(const std::string& t) {
        text = t;
        return true;
    }
    /* Once it stays where it is: a text's own bytes move with a string. */
    const cf_value* settled(cf_type type) {
        if (type == CF_TYPE_TEXT) {
            cf_value_text(&v, text.data(), text.size());
        }
        return &v;
    }
};

/* `x` as an integer of the contract. */
template <typename A> bool whole(A x, cf_i64* out, std::string& why) {
    static_assert(std::is_integral<A>::value, "an integer has integers for its "
                                              "default and its range");
    if (x > A(0) && static_cast<cf_u64>(x) > static_cast<cf_u64>(CF_I64_MAX)) {
        why = "its default or its range is above the greatest integer there is";
        return false;
    }
    *out = static_cast<cf_i64>(x);
    return true;
}

/* The ends of an integer type, as far as the contract has integers. */
template <typename T> struct width {
    static cf_i64 lo() {
        return static_cast<cf_i64>((std::numeric_limits<T>::min)());
    }
    static cf_i64 hi() {
        return (static_cast<cf_u64>((std::numeric_limits<T>::max)()) >
                static_cast<cf_u64>(CF_I64_MAX))
                   ? static_cast<cf_i64>(CF_I64_MAX)
                   : static_cast<cf_i64>((std::numeric_limits<T>::max)());
    }
};

/* What a definition has beside its key. */
struct bounds {
    bounds() : has(false), lo(0), hi(0), real_lo(0.0), real_hi(0.0) {
    }
    bool   has;
    cf_i64 lo, hi;
    double real_lo, real_hi;
};

/* One type a member can have: how a default, an end of a range and a value
   become the contract's and come back. */
template <typename T, typename = void> struct single {
    static_assert(never<T>::value,
                  "cf::load: a member of this type needs a CF_FIELDS or a CF_ENUM "
                  "beside it, or a constructor from std::string");
};

struct single_base {
    static constexpr bool ranged = false;
    static const cf_unit* unit() {
        return nullptr;
    }
    static std::vector<const char*> allowed() {
        return std::vector<const char*>();
    }
    static void limit(bounds&) {
    }
};

template <> struct single<bool> : single_base {
    static constexpr cf_type          type = CF_TYPE_BOOL;
    template <typename A> static bool store(const A& a, stored& s, std::string&) {
        static_assert(std::is_same<A, bool>::value, "a bool has true or false for "
                                                    "its default");
        cf_value_bool(&s.v, a ? CF_TRUE : CF_FALSE);
        return true;
    }
    static bool take(const cf_value& v, bool& out, std::string&) {
        out = v.u.b != CF_FALSE;
        return true;
    }
};

template <typename T>
struct single<T, typename std::enable_if<std::is_integral<T>::value &&
                                         !std::is_same<T, bool>::value>::type>
    : single_base {
    static constexpr cf_type          type   = CF_TYPE_INT;
    static constexpr bool             ranged = true;
    template <typename A> static bool store(const A& a, stored& s, std::string& why) {
        cf_i64 i = 0;
        if (!whole(a, &i, why)) {
            return false;
        }
        s.set_int(i);
        return true;
    }
    template <typename A>
    static bool end(const A& a, cf_i64* i, double*, std::string& why) {
        return whole(a, i, why);
    }
    static void limit(bounds& b) {
        b.has = true;
        b.lo  = width<T>::lo();
        b.hi  = width<T>::hi();
    }
    static bool take(const cf_value& v, T& out, std::string& why) {
        if (v.u.i < width<T>::lo() || v.u.i > width<T>::hi()) {
            why = "the value is outside its type's range";
            return false;
        }
        out = static_cast<T>(v.u.i);
        return true;
    }
};

#if CF_WITH_REAL
template <typename T>
struct single<T, typename std::enable_if<std::is_floating_point<T>::value>::type>
    : single_base {
    static constexpr cf_type          type   = CF_TYPE_REAL;
    static constexpr bool             ranged = true;
    template <typename A> static bool store(const A& a, stored& s, std::string&) {
        static_assert(std::is_arithmetic<A>::value, "a number has numbers for its "
                                                    "default and its range");
        cf_value_real(&s.v, static_cast<double>(a));
        return true;
    }
    template <typename A>
    static bool end(const A& a, cf_i64*, double* r, std::string&) {
        static_assert(std::is_arithmetic<A>::value, "a number has numbers for its "
                                                    "default and its range");
        *r = static_cast<double>(a);
        return true;
    }
    static bool take(const cf_value& v, T& out, std::string& why) {
        const double most = static_cast<double>((std::numeric_limits<T>::max)());
        if (v.u.r - v.u.r == 0.0 && (v.u.r > most || v.u.r < -most)) {
            why = "the value is outside its type's range";
            return false;
        }
        out = static_cast<T>(v.u.r);
        return true;
    }
};
#endif

template <> struct single<std::string> : single_base {
    static constexpr cf_type type = CF_TYPE_TEXT;
    static bool              store(const std::string& a, stored& s, std::string&) {
        return s.set_text(a);
    }
    static bool take(const cf_value& v, std::string& out, std::string&) {
        out.assign(v.u.t.p, v.u.t.n);
        return true;
    }
};

/* The names of an enumeration's values. */
template <typename E> struct names {
    std::vector<std::pair<std::string, E>> all;

    void name(const char* text, E v) {
        all.push_back(std::make_pair(std::string(text), v));
    }
    void name(const char*, E v, const char* text) {
        all.push_back(std::make_pair(std::string(text), v));
    }
    static const names& of() {
        static const names n = made();
        return n;
    }

  private:
    static names made() {
        names n;
        each_name<E>(n);
        return n;
    }
};

template <typename T>
struct single<
    T, typename std::enable_if<std::is_enum<T>::value && has_names<T>::value>::type>
    : single_base {
    static constexpr cf_type type = CF_TYPE_TEXT;
    static bool              store(const T& a, stored& s, std::string& why) {
        for (const auto& n : names<T>::of().all) {
            if (n.second == a) {
                return s.set_text(n.first);
            }
        }
        why = "its default is not among the values CF_ENUM names";
        return false;
    }
    static std::vector<const char*> allowed() {
        std::vector<const char*> a;
        for (const auto& n : names<T>::of().all) {
            a.push_back(n.first.c_str());
        }
        return a;
    }
    static bool take(const cf_value& v, T& out, std::string& why) {
        for (const auto& n : names<T>::of().all) {
            if (n.first.compare(0, std::string::npos, v.u.t.p, v.u.t.n) == 0) {
                out = n.second;
                return true;
            }
        }
        why = "the text is none of the values it can have";
        return false;
    }
};

/* num/den of a second, against the contract's milliseconds: `up` counts are
   `down` milliseconds. */
constexpr std::intmax_t common(std::intmax_t a, std::intmax_t b) {
    return (b == 0) ? a : common(b, a % b);
}
template <typename P> struct tick {
    static constexpr std::intmax_t ms   = 1000 / common(1000, P::den) * P::num;
    static constexpr std::intmax_t den  = P::den / common(1000, P::den);
    static constexpr cf_i64        down = static_cast<cf_i64>(ms / common(ms, den));
    static constexpr cf_i64        up   = static_cast<cf_i64>(den / common(ms, den));
};

template <typename T>
struct single<T, typename std::enable_if<is_duration<T>::value>::type> : single_base {
    typedef typename T::rep                            rep;
    typedef tick<typename T::period>                   t;
    typedef typename std::is_floating_point<rep>::type real;
    static constexpr cf_type                           type   = CF_TYPE_INT;
    static constexpr bool                              ranged = true;

    static const cf_unit* unit() {
        return cf_unit_duration_get();
    }
    template <typename A> static bool store(const A& a, stored& s, std::string& why) {
        cf_i64 i = 0;
        if (!end(a, &i, nullptr, why)) {
            return false;
        }
        s.set_int(i);
        return true;
    }
    /* Any duration: seconds for a member of minutes. */
    template <typename A>
    static bool end(const A& a, cf_i64* i, double*, std::string& why) {
        static_assert(is_duration<A>::value, "a duration has durations for its "
                                             "default and its range");
        typedef tick<typename A::period> u;
        return to_ms<u>(a.count(), i, why, std::is_floating_point<typename A::rep>());
    }
    static void limit(bounds& b) {
        b.has = true;
        b.lo  = 0;
        b.hi  = most(real());
    }
    static bool take(const cf_value& v, T& out, std::string& why) {
        return from_ms(v.u.i, out, why, real());
    }

  private:
    static cf_i64 most(std::true_type) {
        return static_cast<cf_i64>(CF_I64_MAX);
    }
    static cf_i64 most(std::false_type) {
        const cf_i64 n = width<rep>::hi() / t::up;
        return (n > static_cast<cf_i64>(CF_I64_MAX) / t::down)
                   ? static_cast<cf_i64>(CF_I64_MAX)
                   : n * t::down;
    }
    template <typename U, typename N>
    static bool to_ms(N n, cf_i64* i, std::string& why, std::false_type) {
        cf_i64 c = 0;
        if (!whole(n, &c, why)) {
            return false;
        }
        if (c % U::up != 0) {
            why = "its default or its range is not a whole number of milliseconds";
            return false;
        }
        c /= U::up;
        if (c > static_cast<cf_i64>(CF_I64_MAX) / U::down ||
            c < -(static_cast<cf_i64>(CF_I64_MAX) / U::down)) {
            why = "its default or its range is longer than a duration can be";
            return false;
        }
        *i = c * U::down;
        return true;
    }
    template <typename U, typename N>
    static bool to_ms(N n, cf_i64* i, std::string& why, std::true_type) {
        const double d = static_cast<double>(n) * static_cast<double>(U::down) /
                         static_cast<double>(U::up);
        if (!(d > -9.0e18 && d < 9.0e18)) {
            why = "its default or its range is longer than a duration can be";
            return false;
        }
        *i = static_cast<cf_i64>(d + ((d < 0.0) ? -0.5 : 0.5));
        return true;
    }
    static bool from_ms(cf_i64 v, T& out, std::string& why, std::false_type) {
        const cf_i64 n = v / t::down;
        if (v % t::down != 0) {
            why = "the duration is not a whole number of its type's units";
            return false;
        }
        if (n > width<rep>::hi() / t::up || n < width<rep>::lo() / t::up) {
            why = "the duration is outside its type's range";
            return false;
        }
        out = T(static_cast<rep>(n * t::up));
        return true;
    }
    static bool from_ms(cf_i64 v, T& out, std::string&, std::true_type) {
        out = T(static_cast<rep>(static_cast<double>(v) * static_cast<double>(t::up) /
                                 static_cast<double>(t::down)));
        return true;
    }
};

/* A text into a T whose constructor takes a std::string; what that throws is
   the reason the text is refused. */
template <typename T> bool make(const std::string& text, T& out, std::string& why) {
#if CF_CPP_EXCEPTIONS
    try {
        out = T(text);
        return true;
    } catch (const std::exception& e) {
        why = e.what();
        return false;
    }
#else
    (void)why;
    out = T(text);
    return true;
#endif
}

/* Whether make would. */
template <typename T> bool makes(const std::string& text, std::string& why) {
#if CF_CPP_EXCEPTIONS
    try {
        const T t(text);
        (void)t;
        return true;
    } catch (const std::exception& e) {
        why = e.what();
        return false;
    }
#else
    (void)text;
    (void)why;
    return true;
#endif
}

/* The bytes of a UTF-8 text as wide characters of 16 bits, for a path on
   Windows, whose constructor from bytes takes them for the code page's. The
   text is well-formed: the library reads no other. */
inline std::wstring widened(const std::string& s) {
    std::wstring w;
    for (size_t i = 0; i < s.size();) {
        const unsigned c = static_cast<unsigned char>(s[i]);
        const size_t   n = (c < 0x80u) ? 1u : (c < 0xE0u) ? 2u : (c < 0xF0u) ? 3u : 4u;
        unsigned long  u = (n == 1u) ? c : (c & (0xFFu >> (n + 1u)));
        for (size_t k = 1; k < n && i + k < s.size(); ++k) {
            u = (u << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3Fu);
        }
        if (u >= 0x10000ul) {
            w += static_cast<wchar_t>(0xD800ul + ((u - 0x10000ul) >> 10));
            u = 0xDC00ul + ((u - 0x10000ul) & 0x3FFul);
        }
        w += static_cast<wchar_t>(u);
        i += n;
    }
    return w;
}
template <typename T>
bool make_path(const std::string& s, T& out, std::string&, std::true_type) {
    out = T(widened(s));
    return true;
}
template <typename T>
bool make_path(const std::string& s, T& out, std::string& why, std::false_type) {
    return make(s, out, why);
}

template <typename T>
struct single<T, typename std::enable_if<
                     !std::is_same<T, std::string>::value && std::is_class<T>::value &&
                     !is_duration<T>::value && !has_fields<T>::value &&
                     std::is_constructible<T, std::string>::value>::type>
    : single_base {
    static constexpr cf_type type = CF_TYPE_TEXT;
    /* A default is a text, which the type must take, or a value of the type
       when that is a path or gives its text back. */
    static bool store(const char* a, stored& s, std::string& why) {
        return checked(std::string(a), s, why);
    }
    static bool store(const std::string& a, stored& s, std::string& why) {
        return checked(a, s, why);
    }
    static bool store(const T& a, stored& s, std::string&) {
        return s.set_text(text_of(a, is_path<T>()));
    }
    static bool take(const cf_value& v, T& out, std::string& why) {
        return made(std::string(v.u.t.p, v.u.t.n), out, why, is_path<T>());
    }

  private:
    static bool checked(const std::string& a, stored& s, std::string& why) {
        return reads(a, why, is_path<T>()) && s.set_text(a);
    }
    static bool reads(const std::string&, std::string&, std::true_type) {
        return true;
    }
    static bool reads(const std::string& a, std::string& why, std::false_type) {
        return makes<T>(a, why);
    }
    static bool made(const std::string& a, T& out, std::string& why, std::false_type) {
        return make(a, out, why);
    }
    static bool made(const std::string& a, T& out, std::string& why, std::true_type) {
        return make_path(a, out, why,
                         std::is_same<typename T::string_type, std::wstring>());
    }
    static std::string text_of(const T& a, std::true_type) {
        const auto  u = a.u8string();
        std::string s;
        for (auto c : u) {
            s += static_cast<char>(c);
        }
        return s;
    }
    static std::string text_of(const T& a, std::false_type) {
        return static_cast<std::string>(a);
    }
};

/* What is around the type a member has: nothing, a std::optional, a std::vector,
   or a map from std::string, known by its members so that <map> is the
   program's to include. */
enum { PLAIN = 0, OPTIONAL = 1, LIST = 2, MAP = 3 };

template <typename M, typename = void> struct shape {
    typedef M            item;
    static constexpr int kind = PLAIN;
};
template <typename M>
struct shape<M, typename std::enable_if<
                    std::is_same<typename M::key_type, std::string>::value &&
                    !std::is_same<typename M::mapped_type, void>::value>::type> {
    typedef typename M::mapped_type item;
    static constexpr int            kind = MAP;
};
template <typename T, typename A> struct shape<std::vector<T, A>, void> {
    typedef T            item;
    static constexpr int kind = LIST;
};
#if CF_CPP17
template <typename T> struct shape<std::optional<T>, void> {
    typedef T            item;
    static constexpr int kind = OPTIONAL;
};
#endif
template <int K> struct kind_is {};

/* What a member is to the contract: a value or some, a section, a list of
   tables, or a map of them. */
enum { VALUE = 0, SECTION = 1, TABLES = 2, NAMED = 3 };
template <typename M>
struct level_of
    : kind_is<has_fields<M>::value ? SECTION
              : (shape<M>::kind == LIST && has_fields<typename shape<M>::item>::value)
                  ? TABLES
              : (shape<M>::kind == MAP && has_fields<typename shape<M>::item>::value)
                  ? NAMED
                  : VALUE> {};

/* What CF_FIELDS says of one member, whatever its type: one class for all of them, so
   that what reads it is compiled once and not for each type. */
#if defined(__GNUC__) || defined(__clang__)
#define CF_CPP_ONCE __attribute__((noinline))
#elif defined(_MSC_VER)
#define CF_CPP_ONCE __declspec(noinline)
#else
#define CF_CPP_ONCE
#endif
struct said {
    std::vector<stored>      dflt;
    std::vector<std::string> among;
    std::vector<const char*> env;     /* cf::env */
    std::vector<const char*> options; /* cf::alias */
    std::string              why;     /* it cannot be a definition */
    bounds                   range;
    const char*              named; /* cf::key */
    const char*              about; /* cf::doc */
    unsigned                 bits;
    int                      given;
    bool                     has;
    bool                     word;    /* cf::argument */
    cf_text_format           written; /* cf::format */
    cf_i64                   stride;  /* cf::step */

    /* One copy of each in a program, where a compiler would put them into every member
       of every struct. */
    CF_CPP_ONCE said()
        : named(nullptr), about(nullptr), bits(0), given(0), has(false), word(false),
          written(CF_FORMAT_NONE), stride(0) {
    }
    CF_CPP_ONCE ~said() {
    }
    said(const said&)            = delete;
    said& operator=(const said&) = delete;
};
template <typename M> struct spec : said {
    typedef typename shape<M>::item T;
    typedef single<T>               one;

    const M* mine; /* the member of a struct made by itself */

    template <typename... A> explicit spec(const M& m, const A&... a) : mine(&m) {
        one::limit(range);
        const int each[] = {0, (say(a), 0)...};
        (void)each;
        if (given == 2 && why.empty()) {
            why = "a range has two ends";
        }
    }

    void say(const flags_t& f) {
        bits |= f.bits;
    }
    void say(const key_t& k) {
        named = k.name;
    }
    void say(const doc_t& d) {
        about = d.text;
    }
    void say(const env_t& e) {
        env.push_back(e.name);
    }
    void say(const alias_t& a) {
        options.push_back(a.name);
    }
    void say(const argument_t&) {
        word = true;
    }
    void say(const format_t& f) {
        written = f.is;
    }
    void say(const step_t& s) {
        stride = s.by;
        if (s.by < 1 && why.empty()) {
            why = "a step is 1 or more";
        }
    }
    void say(const among_t& a) {
        among = a.texts;
    }
    template <typename A, typename B> void say(const in_t<A, B>& r) {
        end(r.lo, false, std::integral_constant<bool, one::ranged>());
        end(r.hi, true, std::integral_constant<bool, one::ranged>());
    }
    void say(const own_t&) {
        ++given;
        store_own(*mine, kind_is<shape<M>::kind>());
    }
    template <typename A> void say(const list_t<A>& l) {
        static_assert(shape<M>::kind == LIST, "cf::list is a std::vector's default");
        ++given;
        has = true;
        for (const auto& i : l.items) {
            store(i);
        }
    }
    /* The default, then the ends of the range. */
    template <typename A> void say(const A& a) {
        switch (++given) {
        case 1:
            first(a, std::integral_constant<bool, shape<M>::kind == LIST>());
            break;
        case 2:
            end(a, false, std::integral_constant<bool, one::ranged>());
            break;
        case 3:
            end(a, true, std::integral_constant<bool, one::ranged>());
            break;
        default:
            why = "it has more than a default and the two ends of a range";
            break;
        }
    }

  private:
    template <typename A> void store(const A& a) {
        dflt.push_back(stored());
        if (!one::store(a, dflt.back(), why)) {
            dflt.pop_back();
        }
    }
    template <typename A> void first(const A& a, std::false_type) {
        if (shape<M>::kind == MAP) {
            why = "a map has no default but cf::own, which is empty";
            return;
        }
        has = true;
        store(a);
    }
    template <typename A> void first(const A&, std::true_type) {
        static_assert(never<A>::value, "a std::vector's default is cf::list(...)");
    }
    template <int K> void store_own(const M& m, kind_is<K>) {
        has = true;
        store(m);
    }
    void store_own(const M& m, kind_is<OPTIONAL>) {
        if (m) {
            has = true;
            store(*m);
        }
    }
    void store_own(const M& m, kind_is<LIST>) {
        has = true;
        for (auto i = m.begin(); i != m.end(); ++i) {
            store(*i);
        }
    }
    void store_own(const M& m, kind_is<MAP>) {
        has = true;
        if (!m.empty()) {
            why = "the default of a map is an empty one";
        }
    }
    template <typename A> void end(const A& a, bool hi, std::true_type) {
        const bounds of = limits();
        cf_i64       i  = 0;
        double       r  = 0.0;
        if (!one::end(a, &i, &r, why)) {
            return;
        }
        if (of.has && (i < of.lo || i > of.hi) && one::unit() == nullptr) {
            why = "its range is wider than its type";
            return;
        }
        range.has = true;
        if (hi) {
            range.hi      = i;
            range.real_hi = r;
        } else {
            range.lo      = i;
            range.real_lo = r;
        }
    }
    template <typename A> void end(const A&, bool, std::false_type) {
        why = "its type has no range";
    }
    static bounds limits() {
        bounds b;
        one::limit(b);
        return b;
    }
};

/* A definition refused before the library could see it. */
inline void refuse_definition(cf_builder* b, Error& err, const std::string& key,
                              const std::string& why) {
    cf_def d;
    if (err.ok()) {
        cf_error_set(err.raw(), CF_E_DEFINITION, key.c_str(), 0, "%s: %s", key.c_str(),
                     why.c_str());
    }
    cf_def_init(&d, CF_TYPE_TEXT, key.c_str());
    d.size = 0; /* so that create() refuses, whoever calls it */
    cf_builder_define(b, &d);
}

/* The names of a map in a definition's key. */
inline const char* any_name() {
    return ".<name>";
}

inline void define_said(cf_builder* b, Error& err, const std::string& key, said& s,
                        int kind, cf_type type, const cf_unit* unit,
                        std::vector<const char*> allowed) {
    std::vector<cf_value> values;
    cf_def                d;

    const std::string whole = (kind == MAP) ? key + any_name() : key;

    if (!s.why.empty()) {
        refuse_definition(b, err, key, s.why);
        return;
    }
    cf_def_init(&d, type, whole.c_str());
    d.flags       = s.bits;
    d.description = s.about;
    d.unit        = unit;
    d.format      = s.written;
    d.step        = s.stride;
    if (kind == OPTIONAL) {
        d.flags |= CF_NULLABLE;
    } else if (!s.has && kind != MAP) {
        d.flags |= CF_REQUIRED;
    } else {
        /* it may be absent */
    }
    if (s.range.has) {
        d.has_range = CF_TRUE;
        d.imin      = s.range.lo;
        d.imax      = s.range.hi;
#if CF_WITH_REAL
        d.rmin = s.range.real_lo;
        d.rmax = s.range.real_hi;
#endif
    }
    for (const std::string& a : s.among) {
        allowed.push_back(a.c_str());
    }
    if (!allowed.empty()) {
        allowed.push_back(nullptr);
        d.allowed = allowed.data();
    }
    for (stored& v : s.dflt) {
        values.push_back(*v.settled(type));
    }
    if (kind == LIST) {
        d.list_mode          = CF_LIST_REPLACE;
        d.list_separator     = ',';
        d.has_default        = s.has ? CF_TRUE : CF_FALSE;
        d.list_defaults      = values.empty() ? nullptr : values.data();
        d.list_default_count = values.size();
    } else if (s.has && kind != MAP) {
        d.has_default   = CF_TRUE;
        d.default_value = values[0];
    }
    if (cf_builder_define(b, &d) != CF_FALSE) {
        for (const char* name : s.env) {
            cf_builder_env_name(b, whole.c_str(), name);
        }
        for (const char* name : s.options) {
            cf_builder_alias(b, whole.c_str(), name);
        }
        if (s.word) {
            cf_builder_argument(b, whole.c_str());
        }
    }
}
template <typename M>
void define_member(cf_builder* b, Error& err, const std::string& key, spec<M>& s) {
    typedef typename spec<M>::one one;
    define_said(b, err, key, s, shape<M>::kind, one::type, one::unit(), one::allowed());
}

/* What CF_FIELDS says of a list of tables: how many there may be, and whether
   there must be any said. */
template <typename M> struct tables_spec {
    std::string why;
    bounds      range;
    const M*    mine;
    const char* named;
    const char* about;
    unsigned    bits;
    int         given;
    bool        has;

    template <typename... A>
    explicit tables_spec(const M& m, const A&... a)
        : mine(&m), named(nullptr), about(nullptr), bits(0), given(0), has(false) {
        const int each[] = {0, (say(a), 0)...};
        (void)each;
        range.hi = range.has ? range.hi : static_cast<cf_i64>(CF_I64_MAX);
        if (given == 2 && why.empty()) {
            why = "a range has two ends";
        }
    }
    void say(const flags_t& f) {
        bits |= f.bits;
    }
    void say(const key_t& k) {
        named = k.name;
    }
    void say(const doc_t& d) {
        about = d.text;
    }
    template <typename A, typename B> void say(const in_t<A, B>& r) {
        range.has = whole(r.lo, &range.lo, why) && whole(r.hi, &range.hi, why);
    }
    void say(const own_t&) {
        ++given;
        has = true;
        if (!mine->empty()) {
            why = "the default of a list of tables is an empty one";
        }
    }
    /* The ends of the range, after the default. */
    template <typename A> void say(const A& a) {
        switch (++given) {
        case 2:
            (void)whole(a, &range.lo, why);
            break;
        case 3:
            range.has = whole(a, &range.hi, why);
            break;
        default:
            why = "a list of tables has cf::own for its default, and the two ends "
                  "of a range";
            break;
        }
    }
};

/* Its length, when something is said of it. */
template <typename M>
void define_length(cf_builder* b, const std::string& key, const tables_spec<M>& s) {
    cf_def d;

    if (s.has && !s.range.has && s.about == nullptr && s.bits == 0u) {
        return;
    }
    cf_def_init(&d, CF_TYPE_INT, key.c_str());
    d.flags       = s.bits | (s.has ? 0u : static_cast<unsigned>(CF_REQUIRED));
    d.description = s.about;
    d.has_range   = CF_TRUE;
    d.imin        = s.range.lo;
    d.imax        = s.range.hi;
    cf_builder_define(b, &d);
}

/* The key of a member: what is before the first comma or blank of its text. */
inline std::string member_name(const char* text) {
    const std::string t(text);
    return t.substr(0, t.find_first_of(", \t\n"));
}
/* A member's key: its own name under the struct's, or the whole one that cf::key says.
 */
CF_CPP_ONCE inline std::string member_key(const std::string& prefix, const char* named,
                                          const char* text) {
    return (named != nullptr) ? std::string(named) : prefix + member_name(text);
}

/* A section says no more than its key and what it is for. */
struct section_spec {
    const char* named = nullptr;
    const char* about = nullptr;

    template <typename... A> explicit section_spec(const A&... a) {
        const int all[] = {0, (say(a), 0)...};
        (void)all;
    }

  private:
    void say(const key_t& k) {
        named = k.name;
    }
    void say(const doc_t& d) {
        about = d.text;
    }
    template <typename T> void say(const T&) {
        static_assert(never<T>::value,
                      "a member that is a section takes cf::key and cf::doc, and "
                      "nothing else");
    }
};

/* The structs a definer is inside of: one with a list of itself has no last
   table. */
struct chain {
    const void*  id;
    const chain* up;
};
template <typename T> const void* type_id() {
    static const char here = 0;
    return &here;
}

/* member_key, where a whole key is refused for a struct that a list or a map has. */
CF_CPP_ONCE inline std::string defined_key(cf_builder* b, Error& err,
                                           const std::string& prefix, const char* named,
                                           const char* text) {
    if (named != nullptr && (prefix.find(".*.") != std::string::npos ||
                             prefix.find('<') != std::string::npos)) {
        refuse_definition(b, err, prefix + member_name(text),
                          "cf::key is a whole key, and a table in a list or a map "
                          "has none");
    }
    return member_key(prefix, named, text);
}

template <typename S> class definer {
  public:
    definer(cf_builder* b, Error& err, const S& mine, const std::string& prefix,
            const chain* up = nullptr)
        : b_(b), err_(err), mine_(mine), prefix_(prefix), within_{type_id<S>(), up} {
    }
    template <typename O, typename M, typename... A>
    void field(const char* text, M O::* m, const A&... a) {
        put(text, mine_.*m, level_of<M>(), a...);
    }

  private:
    template <typename M, typename... A>
    void put(const char* text, const M& m, kind_is<SECTION>, const A&... a) {
        const section_spec s(a...);
        const std::string  key = key_of(s.named, text);
        definer<M>         in(b_, err_, m, key + ".", &within_);
        each_field<M>(in);
        if (s.about != nullptr) {
            cf_builder_describe(b_, key.c_str(), s.about);
        }
    }
    template <typename M, typename... A>
    void put(const char* text, const M& m, kind_is<VALUE>, const A&... a) {
        spec<M> s(m, a...);
        define_member(b_, err_, key_of(s.named, text), s);
    }
    template <typename M, typename... A>
    void put(const char* text, const M& m, kind_is<TABLES>, const A&... a) {
        typedef typename shape<M>::item T;
        const tables_spec<M>            s(m, a...);
        const std::string               key    = key_of(s.named, text);
        const T                         one    = T();
        const bool                      itself = inside(type_id<T>());

        if (itself || !s.why.empty() || (s.bits & CF_SENSITIVE) != 0u) {
            refuse_definition(b_, err_, key,
                              itself           ? "a struct inside itself"
                              : !s.why.empty() ? s.why
                                               : "a list of structs is not secret; "
                                                 "their members are");
            return;
        }
        define_length(b_, key + ".count", s);
        definer<T> in(b_, err_, one, key + ".*.", &within_);
        each_field<T>(in);
    }

    template <typename M, typename... A>
    void put(const char* text, const M& m, kind_is<NAMED>, const A&... a) {
        typedef typename shape<M>::item T;
        const tables_spec<M>            s(m, a...);
        const std::string               key = key_of(s.named, text);
        const T                         one = T();
        std::string                     why = s.why;

        if (inside(type_id<T>())) {
            why = "a struct inside itself";
        } else if (s.range.has || s.bits != 0u) {
            why = "a map of structs takes cf::own, cf::key and cf::doc, and nothing "
                  "else";
        }
        if (!why.empty()) {
            refuse_definition(b_, err_, key, why);
            return;
        }
        definer<T> in(b_, err_, one, key + any_name() + ".", &within_);
        each_field<T>(in);
        if (s.about != nullptr) {
            cf_builder_describe(b_, key.c_str(), s.about);
        }
    }

    bool inside(const void* id) const {
        bool itself = false;
        for (const chain* c = &within_; c != nullptr; c = c->up) {
            itself = itself || c->id == id;
        }
        return itself;
    }

    std::string key_of(const char* named, const char* text) {
        return defined_key(b_, err_, prefix_, named, text);
    }

    cf_builder* b_;
    Error&      err_;
    const S&    mine_;
    std::string prefix_;
    chain       within_;
};

/* A key's value as the contract has it: CF_E_KEY when it has none. */
inline cf_code fetch(const cf_config* c, const std::string& key, cf_type type,
                     cf_value& v) {
    cf_code     code = CF_E_CONVERT;
    cf_bool     b    = CF_FALSE;
    cf_i64      i    = 0;
    const char* p    = nullptr;
    size_t      n    = 0;

    if (!cf_has(c, key.c_str())) {
        return CF_E_KEY;
    }
    if (type == CF_TYPE_BOOL) {
        code = cf_try_bool(c, key.c_str(), &b);
        cf_value_bool(&v, b);
    } else if (type == CF_TYPE_INT) {
        code = cf_try_int(c, key.c_str(), &i);
        cf_value_int(&v, i);
#if CF_WITH_REAL
    } else if (type == CF_TYPE_REAL) {
        double r = 0.0;
        code     = cf_try_real(c, key.c_str(), &r);
        cf_value_real(&v, r);
#endif
    } else if (type == CF_TYPE_TEXT) {
        code = cf_try_text(c, key.c_str(), &p, &n);
        cf_value_text(&v, (p != nullptr) ? p : "", n);
    }
    return code;
}

/* The refusal of a value the contract took, in the words of its type; a
   secret's has no reason, which could have the value in it. */
inline bool refuse_value(const cf_config* c, Error& err, const std::string& key,
                         unsigned bits, const std::string& why) {
    const char* at = cf_where(c, key.c_str());
    cf_error_set(err.raw(), CF_E_CONVERT, key.c_str(), at, "%s%s%s: %s",
                 (at != nullptr) ? at : "", (at != nullptr) ? ": " : "", key.c_str(),
                 ((bits & CF_SENSITIVE) != 0u) ? "the value is not of its type"
                                               : why.c_str());
    return false;
}

/* `out` from the key: 1, 0 when it has no value, -1 refused. */
template <typename T>
int read_one(const cf_config* c, Error& err, const std::string& key, unsigned bits,
             T& out) {
    cf_value      v;
    std::string   why  = "the value is not of its type";
    const cf_code code = fetch(c, key, single<T>::type, v);

    if (code == CF_E_KEY) {
        return 0;
    }
    if (code != CF_OK || !single<T>::take(v, out, why)) {
        (void)refuse_value(c, err, key, bits, why);
        return -1;
    }
    return 1;
}

inline bool missing(Error& err, const std::string& key) {
    cf_error_set(err.raw(), CF_E_REQUIRED, key.c_str(), 0,
                 "'%s' is required and has no value", key.c_str());
    return false;
}

/* The member itself, or the item of it that is read; a T() where one is needed is
   the member's own type's. */
template <typename M>
bool read_member(const cf_config* c, Error& err, const std::string& key, spec<M>& s,
                 M& out, kind_is<PLAIN>) {
    std::string why;
    const int   r = read_one(c, err, key, s.bits, out);
    if (r != 0) {
        return r > 0;
    }
    if (!s.has || s.dflt.empty()) {
        return missing(err, key);
    }
    return single<M>::take(*s.dflt[0].settled(single<M>::type), out, why) ||
           refuse_value(c, err, key, s.bits, why);
}

#if CF_CPP17
template <typename M>
bool read_member(const cf_config* c, Error& err, const std::string& key, spec<M>& s,
                 M& out, kind_is<OPTIONAL>) {
    typedef typename spec<M>::T T;
    std::string                 why;
    T                           item{};
    const int                   r = read_one(c, err, key, s.bits, item);
    if (r < 0) {
        return false;
    }
    if (r == 0) {
        if (!s.has || s.dflt.empty()) {
            out.reset();
            return true;
        }
        if (!single<T>::take(*s.dflt[0].settled(single<T>::type), item, why)) {
            return refuse_value(c, err, key, s.bits, why);
        }
    }
    out = std::move(item);
    return true;
}
#endif

template <typename M>
bool read_member(const cf_config* c, Error& err, const std::string& key, spec<M>& s,
                 M& out, kind_is<LIST>) {
    typedef typename spec<M>::T T;
    std::string                 why;
    cf_i64                      n = 0;

    out.clear();
    if (cf_try_int(c, (key + ".count").c_str(), &n) != CF_OK) {
        if (!s.has) {
            return missing(err, key);
        }
        for (stored& v : s.dflt) {
            T item{};
            if (!single<T>::take(*v.settled(single<T>::type), item, why)) {
                return refuse_value(c, err, key, s.bits, why);
            }
            out.push_back(std::move(item));
        }
        return true;
    }
    for (cf_i64 i = 0; i < n; ++i) {
        const std::string at = key + "." + std::to_string(i);
        T                 item{};
        const int         r = read_one(c, err, at, s.bits, item);
        if (r <= 0) {
            return (r < 0) ? false : missing(err, at);
        }
        out.push_back(std::move(item));
    }
    return true;
}

/* Each name under `key`, in order; `each` is false to stop. */
template <typename F>
bool each_named(const cf_config* c, const std::string& key, const F& each) {
    cf_iter it;

    (void)cf_iter_children(&it, c, key.c_str());
    while (cf_iter_next(&it) != CF_FALSE) {
        if (!each(std::string(it.name, it.namelen))) {
            return false;
        }
    }
    return true;
}

template <typename M>
bool read_member(const cf_config* c, Error& err, const std::string& key, spec<M>& s,
                 M& out, kind_is<MAP>) {
    out.clear();
    return each_named(c, key, [&](const std::string& name) {
        const std::string   at = key + "." + name;
        typename spec<M>::T item{};
        const int           r = read_one(c, err, at, s.bits, item);

        if (r <= 0) {
            return (r < 0) ? false : missing(err, at);
        }
        out.emplace(name, std::move(item));
        return true;
    });
}

template <typename S> class reader {
  public:
    reader(const cf_config* c, Error& err, const S& mine, S& out,
           const std::string& prefix)
        : c_(c), err_(err), mine_(mine), out_(out), prefix_(prefix), ok_(true) {
    }
    template <typename O, typename M, typename... A>
    void field(const char* text, M O::* m, const A&... a) {
        if (ok_) {
            ok_ = get(text, mine_.*m, out_.*m, level_of<M>(), a...);
        }
    }
    bool ok() const {
        return ok_;
    }

  private:
    template <typename M, typename... A>
    bool get(const char* text, const M& mine, M& out, kind_is<SECTION>, const A&... a) {
        const char* k = section_spec(a...).named;
        reader<M>   in(c_, err_, mine, out, member_key(prefix_, k, text) + ".");
        each_field<M>(in);
        return in.ok();
    }
    template <typename M, typename... A>
    bool get(const char* text, const M& mine, M& out, kind_is<TABLES>, const A&... a) {
        typedef typename shape<M>::item T;
        const tables_spec<M>            s(mine, a...);
        const std::string               key = member_key(prefix_, s.named, text);
        const T                         one = T();
        cf_i64                          n   = 0;

        out.clear();
        if (cf_try_int(c_, (key + ".count").c_str(), &n) != CF_OK) {
            return s.has || missing(err_, key + ".count");
        }
        for (cf_i64 i = 0; i < n; ++i) {
            out.push_back(T());
            reader<T> in(c_, err_, one, out.back(),
                         key + "." + std::to_string(i) + ".");
            each_field<T>(in);
            if (!in.ok()) {
                return false;
            }
        }
        return true;
    }
    template <typename M, typename... A>
    bool get(const char* text, const M& mine, M& out, kind_is<NAMED>, const A&... a) {
        typedef typename shape<M>::item T;
        const tables_spec<M>            s(mine, a...);
        const std::string               key = member_key(prefix_, s.named, text);
        const T                         one = T();

        out.clear();
        return each_named(c_, key, [&](const std::string& name) {
            reader<T> in(c_, err_, one, out[name], key + "." + name + ".");
            each_field<T>(in);
            return in.ok();
        });
    }
    template <typename M, typename... A>
    bool get(const char* text, const M& mine, M& out, kind_is<VALUE>, const A&... a) {
        spec<M> s(mine, a...);
        return read_member(c_, err_, member_key(prefix_, s.named, text), s, out,
                           kind_is<shape<M>::kind>());
    }

    const cf_config* c_;
    Error&           err_;
    const S&         mine_;
    S&               out_;
    std::string      prefix_;
    bool             ok_;
};

/* A real as it is written: a float that the configuration's double reads as is that
   double, and another has the digits it is known by, 0.1 and not 0.100000001490116. */
#if CF_WITH_REAL
inline double real_out(const cf_config*, const std::string&, double x) {
    return x;
}
inline double real_out(const cf_config* c, const std::string& key, float x) {
    double has = 0.0;
    double ten = 1.0;

    if (cf_try_real(c, key.c_str(), &has) == CF_OK && x >= static_cast<float>(has) &&
        x <= static_cast<float>(has)) { /* and a NaN is not */
        return has;
    }
    for (int i = 0; i < 10; ++i, ten *= 10.0) {
        const double up = static_cast<double>(x) * ten;
        if (!(up < 9007199254740992.0 && up > -9007199254740992.0)) {
            break;
        }
        const double d =
            static_cast<double>(static_cast<cf_i64>(up < 0.0 ? up - 0.5 : up + 0.5)) /
            ten;
        if (!(static_cast<float>(d) < x) && !(static_cast<float>(d) > x)) {
            return d;
        }
    }
    return static_cast<double>(x);
}
#endif
template <typename T>
const T& value_out(const cf_config*, const std::string&, const T& x) {
    return x;
}
#if CF_WITH_REAL
inline double value_out(const cf_config* c, const std::string& key, const float& x) {
    return real_out(c, key, x);
}
#endif

/* The struct into an edit, each member as `reader` reads it. */
template <typename S> class writer {
  public:
    writer(const cf_config* c, cf_edit* e, Error& err, const S& mine, const S& in,
           const std::string& prefix)
        : c_(c), e_(e), err_(err), mine_(mine), in_(in), prefix_(prefix), bits_(0),
          ok_(true) {
    }
    template <typename O, typename M, typename... A>
    void field(const char* text, M O::* m, const A&... a) {
        if (ok_) {
            ok_ = put(text, mine_.*m, in_.*m, level_of<M>(), a...);
        }
    }
    bool ok() const {
        return ok_;
    }

  private:
    bool refuse(const std::string& key, const std::string& why) {
        cf_error_set(err_.raw(), CF_E_CONVERT, key.c_str(), 0, "%s: %s", key.c_str(),
                     why.c_str());
        return false;
    }
    bool said(const std::string& key, cf_bool ok) {
        return ok != CF_FALSE || refuse(key, "no room for the change, or no key");
    }
    /* A map's name, which is one part of a key. */
    bool named(const std::string& key, const std::string& name) {
        return (!name.empty() && name.find('.') == std::string::npos &&
                cf_key_valid(name.data(), name.size()) != CF_FALSE) ||
               refuse(key, "one of its names is no part of a key");
    }
    template <typename T> bool one(const std::string& key, const T& x) {
        stored      s;
        std::string why;

        if (!single<T>::store(value_out(c_, key, x), s, why)) {
            return refuse(key, why);
        }
        const cf_value* v = s.settled(single<T>::type);
        switch (v->type) {
        case CF_TYPE_BOOL:
            return said(key, cf_edit_set_bool(e_, key.c_str(), v->u.b));
        case CF_TYPE_INT:
            return said(key, cf_edit_set_int(e_, key.c_str(), v->u.i));
#if CF_WITH_REAL
        case CF_TYPE_REAL:
            return said(key, cf_edit_set_real(e_, key.c_str(), v->u.r));
#endif
        default:
            break;
        }
        return s.text.find('\0') == std::string::npos
                   ? said(key, cf_edit_set_text(e_, key.c_str(), s.text.c_str()))
                   : refuse(key, "the text has a NUL character in it");
    }
    template <typename M>
    bool value(const std::string& key, const M& in, kind_is<PLAIN>) {
        return one(key, in);
    }
#if CF_CPP17
    template <typename M>
    bool value(const std::string& key, const M& in, kind_is<OPTIONAL>) {
        return in ? one(key, *in) : said(key, cf_edit_unset(e_, key.c_str()));
    }
#endif
    template <typename M>
    bool value(const std::string& key, const M& in, kind_is<LIST>) {
        size_t n = 0;
        for (auto i = in.begin(); i != in.end(); ++i, ++n) {
            const typename shape<M>::item& x = *i;
            if (!one(key + "." + std::to_string(n), x)) {
                return false;
            }
        }
        return length(key, n);
    }
    template <typename M>
    bool value(const std::string& key, const M& in, kind_is<MAP>) {
        bool ok = said(key, cf_edit_unset(e_, key.c_str()));
        for (auto i = in.begin(); ok && i != in.end(); ++i) {
            ok = named(key, i->first) && one(key + "." + i->first, i->second);
        }
        return ok;
    }
    /* An empty container does not tell a list that may be null and is from an empty
       one: where there is none, it stays so, and what the edit gave it before goes. */
    bool length(const std::string& key, size_t n) {
        const std::string at = key + ".count";
        if (n == 0 && (bits_ & static_cast<unsigned>(CF_NULLABLE)) != 0u &&
            cf_has(c_, at.c_str()) == CF_FALSE) {
            return said(key, cf_edit_unset(e_, key.c_str()));
        }
        return said(key, cf_edit_set_int(e_, at.c_str(), static_cast<cf_i64>(n)));
    }
    template <typename T> bool table(const std::string& prefix, const T& in) {
        const T   mine = T();
        writer<T> w(c_, e_, err_, mine, in, prefix);
        each_field<T>(w);
        return w.ok();
    }

    template <typename M, typename... A>
    bool put(const char* text, const M& mine, const M& in, kind_is<SECTION>,
             const A&... a) {
        const char* k = section_spec(a...).named;
        writer<M>   w(c_, e_, err_, mine, in, member_key(prefix_, k, text) + ".");
        each_field<M>(w);
        return w.ok();
    }
    template <typename M, typename... A>
    bool put(const char* text, const M& mine, const M& in, kind_is<TABLES>,
             const A&... a) {
        const tables_spec<M> s(mine, a...);
        const std::string    key = member_key(prefix_, s.named, text);
        size_t               n   = 0;
        bits_                    = s.bits;
        for (auto i = in.begin(); i != in.end(); ++i, ++n) {
            if (!table(key + "." + std::to_string(n) + ".", *i)) {
                return false;
            }
        }
        return length(key, n);
    }
    template <typename M, typename... A>
    bool put(const char* text, const M& mine, const M& in, kind_is<NAMED>,
             const A&... a) {
        const tables_spec<M> s(mine, a...);
        const std::string    key = member_key(prefix_, s.named, text);
        bool                 ok  = said(key, cf_edit_unset(e_, key.c_str()));
        for (auto i = in.begin(); ok && i != in.end(); ++i) {
            ok = named(key, i->first) && table(key + "." + i->first + ".", i->second);
        }
        return ok;
    }
    template <typename M, typename... A>
    bool put(const char* text, const M& mine, const M& in, kind_is<VALUE>,
             const A&... a) {
        const spec<M> s(mine, a...);
        bits_ = s.bits;
        return value(member_key(prefix_, s.named, text), in, kind_is<shape<M>::kind>());
    }

    const cf_config* c_;
    cf_edit*         e_;
    Error&           err_;
    const S&         mine_;
    const S&         in_;
    std::string      prefix_;
    unsigned         bits_; /* the flags of the member that is written */
    bool             ok_;
};

} /* namespace detail */

/* ------------------------------------------------------------------ *
 * Contract
 *
 * The two halves of load, for a program that keeps its Config - for
 * explain(), for a reload:
 *
 *     const cf::Contract<Settings> contract;
 *     cf::Config cfg = cf::Builder("myapp", argc, argv).define(contract).create();
 *     Settings   s;
 *     cf::Error  err;
 *     if (!cfg || !contract.read(cfg, s, err)) { ... }
 * ------------------------------------------------------------------ */

template <typename S> class Contract {
    static_assert(detail::has_fields<S>::value,
                  "cf::load: the struct needs a CF_FIELDS beside it, in its namespace");

  public:
    Contract() : mine_(), err_(), prefix_() {
    }
    /* With every key under this one, for a second struct of the same type:
       Contract<Cache>("cache.a") (2.9). A cf::key stays as it is. */
    explicit Contract(const std::string& under)
        : mine_(), err_(), prefix_(under.empty() ? under : under + ".") {
    }

    /* Builder::define(contract) calls this. */
    void defineInto(cf_builder* b) const {
        err_ = Error();
        detail::definer<S> d(b, err_, mine_, prefix_);
        detail::each_field<S>(d);
    }
    /* What defineInto found that no contract can say: a default its type does
       not take, half a range. create() then refuses too. */
    const Error& error() const {
        return err_;
    }

    /* The struct from a configuration that the contract is in. `out` is as it
       was when this is false, and `err` says why. */
    bool read(const Config& c, S& out, Error& err) const {
        S                 made = S();
        detail::reader<S> r(c.raw(), err, mine_, made, prefix_);
        detail::each_field<S>(r);
        if (r.ok()) {
            out = std::move(made);
        }
        return r.ok();
    }

    /* The struct written back (2.9): what is not as `c` has it goes into `e`, an edit
       of `c`, and e.commit() writes it.

           s.port = 9090;
           cf::Edit e(cfg, "user");
           if (!contract.edit(cfg, e, s, err) || !e.commit(0, &err)) { ... }

       False, with `err`, for a value that cannot be one: do not commit then. */
    bool edit(const Config& c, Edit& e, const S& in, Error& err) const {
        const size_t      from = e.size();
        detail::writer<S> w(c.raw(), e.raw(), err, mine_, in, prefix_);
        if (e.raw() == nullptr) {
            cf_error_set(err.raw(), CF_E_SOURCE, 0, 0, "no edit to write to");
            return false;
        }
        detail::each_field<S>(w);
        if (w.ok()) {
            e.changes(from);
        }
        return w.ok();
    }

  private:
    S             mine_;
    mutable Error err_;
    std::string   prefix_;
};

namespace detail {
/* What try_load does that no struct has a part in: nothing, and `err`, where the
   contract or a source is refused. */
CF_CPP_ONCE inline Config created(Builder& b, const Error& said_wrong, Error& err) {
    Config c = b.create();
    if (!said_wrong.ok() || !c) {
        err = said_wrong.ok() ? c.error() : said_wrong;
        return Config();
    }
    return c;
}
} /* namespace detail */

/* The struct from the builder's sources; the builder is empty afterwards. A key
   the struct does not have is the builder's to refuse or not (unknown()). `out` is
   as it was when this is false, and `err` says why. */
template <typename S> bool try_load(S& out, Error& err, Builder& b) {
    const Contract<S> contract;
    b.define(contract);
    const Config c = detail::created(b, contract.error(), err);
    return static_cast<bool>(c) && contract.read(c, out, err);
}
/* From the command line (--server.port=9000), the environment
   (MYAPP_SERVER__PORT) and the defaults; a key the struct does not have is
   refused. */
template <typename S>
bool try_load(S& out, Error& err, const char* name, int argc, char* const* argv) {
    Builder b(name, argc, argv);
    b.unknown(CF_UNKNOWN_REJECT);
    return try_load(out, err, b);
}

#if CF_CPP_EXCEPTIONS
/* The same, throwing cf::Refused: a cf::Error, and a std::exception whose what()
   is for the person who runs the program. */
template <typename S> S load(Builder& b) {
    S     out = S();
    Error e;
    if (!try_load(out, e, b)) {
        throw Refused(e);
    }
    return out;
}
template <typename S> S load(const char* name, int argc, char* const* argv) {
    Builder b(name, argc, argv);
    b.unknown(CF_UNKNOWN_REJECT);
    return load<S>(b);
}
#endif

} /* namespace configforge */
#endif /* CF_CPP11 */

/* ================================================================== *
 * C++17: find<T> as std::optional, value() as a std::variant, items()
 * for structured bindings, and fields() over member pointers.
 *
 *     auto port = cf::find<int>(cfg, "server.port");    // std::optional
 *     for (auto [key, value] : cf::items(cfg, "server")) { ... }
 *
 *     inline const auto settings_fields = cf::fields(
 *         cf::field<&Settings::server, &Server::port>("server.port", 8080, 1, 65535),
 *         cf::field<&Settings::tls>("tls.enabled", false));
 *     auto settings = settings_fields.read<Settings>(cfg);
 *
 * Keys are std::string_view, copied to a terminated buffer for the call
 * (one under CF_KEY_MAX bytes stays on the stack). Text comes back as a
 * std::string_view into the configuration, valid while it is.
 * ================================================================== */

#if CF_CPP17
#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace configforge {

namespace detail {

/* A string_view is not terminated, and the C interface reads up to the
   terminator. */
class key_text {
  public:
    explicit key_text(std::string_view k) {
        if (k.size() < sizeof buf_) {
            std::memcpy(buf_, k.data(), k.size());
            buf_[k.size()] = '\0';
            p_             = buf_;
        } else {
            big_ = std::string(k);
            p_   = big_.c_str();
        }
    }
    key_text(const key_text&)              = delete;
    key_text&   operator=(const key_text&) = delete;
    const char* c_str() const {
        return p_;
    }

  private:
    char        buf_[CF_KEY_MAX + 1];
    std::string big_;
    const char* p_;
};

template <typename> inline constexpr bool always_false = false;

template <typename> struct member_of;
template <typename C, typename M> struct member_of<M C::*> {
    using owner = C;
    using type  = M;
};

/* settings.*&Settings::server.*&Server::port, for any length of path. */
template <typename S, typename M> auto& walk(S& s, M m) {
    return s.*m;
}
template <typename S, typename M, typename... R> auto& walk(S& s, M m, R... r) {
    return walk(s.*m, r...);
}

} /* namespace detail */

/* ------------------------------------------------------------------ *
 * find: a value that may not be there
 *
 * std::nullopt when the key is absent, holds another type, or holds an
 * integer T cannot represent - never a wrapped or truncated value. T is
 * bool, any integer type, float or double, std::string or
 * std::string_view.
 * ------------------------------------------------------------------ */

template <typename T> std::optional<T> find(const Config& c, std::string_view key) {
    detail::key_text k(key);
    if constexpr (std::is_same_v<T, bool>) {
        cf_bool v = CF_FALSE;
        if (cf_try_bool(c.raw(), k.c_str(), &v) == CF_OK) {
            return v != CF_FALSE;
        }
    } else if constexpr (std::is_integral_v<T>) {
        cf_i64 v = 0;
        if (cf_try_int(c.raw(), k.c_str(), &v) == CF_OK) {
            if constexpr (std::is_signed_v<T>) {
                if (v >= (cf_i64)std::numeric_limits<T>::min() &&
                    v <= (cf_i64)std::numeric_limits<T>::max()) {
                    return (T)v;
                }
            } else {
                if (v >= 0 && (cf_u64)v <= (cf_u64)std::numeric_limits<T>::max()) {
                    return (T)v;
                }
            }
        }
    } else if constexpr (std::is_floating_point_v<T>) {
#if CF_WITH_REAL
        double v = 0.0;
        if (cf_try_real(c.raw(), k.c_str(), &v) == CF_OK) {
            return (T)v;
        }
#endif
    } else if constexpr (std::is_same_v<T, std::string> ||
                         std::is_same_v<T, std::string_view>) {
        const char* p = 0;
        size_t      n = 0;
        if (cf_try_text(c.raw(), k.c_str(), &p, &n) == CF_OK) {
            return T(p, n);
        }
    } else {
        static_assert(detail::always_false<T>,
                      "cf::find reads bool, integers, "
                      "reals, std::string and std::string_view");
    }
    return std::nullopt;
}

/* ------------------------------------------------------------------ *
 * value: whatever type the key has
 * ------------------------------------------------------------------ */

using Value = std::variant<std::monostate, bool, cf_i64, double, std::string_view>;

inline Value to_value(const cf_value* v) {
    if (v == 0) {
        return std::monostate();
    }
    switch (v->type) {
    case CF_TYPE_BOOL:
        return v->u.b != CF_FALSE;
    case CF_TYPE_INT:
        return v->u.i;
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        return v->u.r;
#endif
    case CF_TYPE_TEXT:
        return std::string_view(v->u.t.p, v->u.t.n);
    default:
        return std::monostate();
    }
}

inline Value value(const Config& c, std::string_view key) {
    detail::key_text k(key);
    switch (cf_type_of(c.raw(), k.c_str())) {
    case CF_TYPE_BOOL:
        return *find<bool>(c, key);
    case CF_TYPE_INT:
        return *find<cf_i64>(c, key);
#if CF_WITH_REAL
    case CF_TYPE_REAL:
        return *find<double>(c, key);
#endif
    case CF_TYPE_TEXT:
        return *find<std::string_view>(c, key);
    default:
        return std::monostate();
    }
}

/* ------------------------------------------------------------------ *
 * items: every key under a prefix, for a structured binding
 *
 *     for (auto [key, value] : cf::items(cfg, "server")) { ... }
 *
 * items() yields each whole key; children() yields each immediate
 * child's name, the part after the prefix, since a child that is a
 * table has no key of its own. Both, and any text, are views into the
 * configuration.
 * ------------------------------------------------------------------ */

struct Item {
    std::string_view key;
    Value            value;
};

class Items {
  public:
    class iterator {
      public:
        /* An input iterator, so the C++20 part can make Items a view. */
        using value_type      = Item;
        using difference_type = std::ptrdiff_t;

        iterator() = default;
        iterator(const cf_iter& start, bool names)
            : it_(start), done_(false), names_(names) {
            advance();
        }
        bool operator!=(const iterator& o) const {
            return done_ != o.done_;
        }
        bool operator==(const iterator& o) const {
            return done_ == o.done_;
        }
        iterator& operator++() {
            advance();
            return *this;
        }
        void operator++(int) {
            advance();
        }
        Item operator*() const {
            return Item{names_ ? std::string_view(it_.name, it_.namelen)
                               : std::string_view(it_.key, it_.keylen),
                        to_value(it_.value)};
        }

      private:
        void advance() {
            if (!done_ && !cf_iter_next(&it_)) {
                done_ = true;
            }
        }
        cf_iter it_{};
        bool    done_  = true;
        bool    names_ = false;
    };

    Items() = default;
    Items(const Config& c, const char* prefix, bool children)
        : c_(c), names_(children) {
        /* A start that fails leaves the iterator empty: nothing to walk. */
        if (children) {
            (void)cf_iter_children(&start_, c_.raw(), prefix);
        } else {
            (void)cf_iter_keys(&start_, c_.raw(), prefix);
        }
    }
    iterator begin() const {
        return iterator(start_, names_);
    }
    iterator end() const {
        return iterator();
    }

  private:
    Config  c_; /* keeps what the views point into */
    cf_iter start_{};
    bool    names_ = false;
};

inline Items items(const Config& c, const char* prefix = 0) {
    return Items(c, prefix, false);
}

/* Each immediate child once; a table's value is std::monostate. */
inline Items children(const Config& c, const char* prefix) {
    return Items(c, prefix, true);
}

/* ------------------------------------------------------------------ *
 * Fields: the program's struct, by member pointers known at compile time
 *
 * The C++17 form of Binding: the field list is a value, not a heap of
 * objects, it can be declared once beside the struct as an inline
 * constant, and a nested member is a path of member pointers. As with
 * Binding, the list is also the contract (Builder::define(fields)).
 * ------------------------------------------------------------------ */

template <auto First, auto... Rest> class Field {
  public:
    using owner = typename detail::member_of<decltype(First)>::owner;
    using type  = typename detail::member_of<std::tuple_element_t<
        sizeof...(Rest), std::tuple<decltype(First), decltype(Rest)...>>>::type;

    constexpr explicit Field(const Key<type>& k) : key_(k) {
    }

    constexpr const Key<type>& key() const {
        return key_;
    }
    void defineInto(cf_builder* b) const {
        detail::define_key(b, key_);
    }
    void readInto(const Config& c, owner& out) const {
        detail::walk(out, First, Rest...) = c.get(key_);
    }

  private:
    Key<type> key_;
};

/* constexpr, so that a list of keys that can be constants is one, and
   the compiler checks each as Key does (D-75):
   `constexpr auto f = cf::fields(cf::field<&S::port>("server.port", 8080, 1, 65535));`
 */
template <auto First, auto... Rest>
constexpr Field<First, Rest...> field(const char*                          key,
                                      typename Field<First, Rest...>::type dflt  = {},
                                      unsigned                             flags = 0) {
    return Field<First, Rest...>(
        Key<typename Field<First, Rest...>::type>(key, dflt, flags));
}

template <auto First, auto... Rest>
constexpr Field<First, Rest...>
field(const char* key, typename Field<First, Rest...>::type dflt,
      typename Field<First, Rest...>::type lo, typename Field<First, Rest...>::type hi,
      unsigned flags = 0) {
    return Field<First, Rest...>(
        Key<typename Field<First, Rest...>::type>(key, dflt, lo, hi, flags));
}

template <typename... F> class Fields {
  public:
    constexpr explicit Fields(F... f) : f_(std::move(f)...) {
    }

    void defineInto(cf_builder* b) const {
        std::apply([b](const F&... f) { (f.defineInto(b), ...); }, f_);
    }

    template <typename S> void read(const Config& c, S& out) const {
        std::apply([&](const F&... f) { (f.readInto(c, out), ...); }, f_);
    }
    template <typename S> S read(const Config& c) const {
        S out{};
        read(c, out);
        return out;
    }

    static constexpr std::size_t size() {
        return sizeof...(F);
    }

  private:
    std::tuple<F...> f_;
};

template <typename... F> constexpr Fields<F...> fields(F... f) {
    return Fields<F...>(std::move(f)...);
}

} /* namespace configforge */
#endif /* CF_CPP17 */

/* ================================================================== *
 * C++20: a concept for the types a key can be read as, the keys under a
 * prefix as a view for the standard adaptors, std::format of a Setting,
 * a std::span of pairs; under C++23, where the library has
 * std::expected, lookup<T> says why a value is not there.
 *
 *     for (auto [key, value] : cf::items(cfg, "server")
 *                                  | std::views::filter(is_int)) { ... }
 *     std::string line = std::format("port {}", cfg["server.port"]);
 *     std::expected<int, cf::Error> port = cf::lookup<int>(cfg, "server.port");
 * ================================================================== */

#if CF_CPP20
#include <concepts>
#include <format>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#if defined(__cpp_lib_expected) && __cpp_lib_expected >= 202202L
#include <expected>
#define CF_CPP_EXPECTED 1
#else
#define CF_CPP_EXPECTED 0
#endif

namespace configforge {

/* The types a key can be read as. */
template <typename T>
concept readable =
    std::same_as<T, bool> || std::integral<T> || std::floating_point<T> ||
    std::same_as<T, std::string> || std::same_as<T, std::string_view>;

/* find<T>, constrained: cf::get_or<unsigned char>(...) compiles, a
   cf::get_or<std::vector<int>>(...) is refused by the concept's name. */
template <readable T> T get_or(const Config& c, std::string_view key, T fallback) {
    std::optional<T> v = find<T>(c, key);
    return v ? *v : fallback;
}

/* A derived snapshot from any contiguous run of pairs. */
inline Config derive(const Config& c, const char* source,
                     std::span<const cf_pair> pairs) {
    return c.derive(source, pairs.data(), pairs.size());
}

/* The value as text - an int as digits, text as itself, an absent key
   as nothing - which is what std::format prints for a Setting. */
inline std::string to_text(const Value& v) {
    return std::visit(
        [](const auto& x) -> std::string {
            using X = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<X, std::monostate>) {
                return std::string();
            } else if constexpr (std::is_same_v<X, bool>) {
                return x ? "true" : "false";
            } else if constexpr (std::is_same_v<X, std::string_view>) {
                return std::string(x);
            } else {
                return std::format("{}", x);
            }
        },
        v);
}

#if CF_CPP_EXPECTED
/* load, with the refusal as a value. */
template <typename S> std::expected<S, Error> try_load(Builder& b) {
    S     out{};
    Error e;
    if (!try_load(out, e, b)) {
        return std::unexpected(e);
    }
    return out;
}
template <typename S>
std::expected<S, Error> try_load(const char* name, int argc, char* const* argv) {
    Builder b(name, argc, argv);
    b.unknown(CF_UNKNOWN_REJECT);
    return try_load<S>(b);
}

/* A value, or why there is none: CF_E_KEY when the key is absent,
   CF_E_CONVERT when it holds another type or an integer T cannot
   represent, with the key in the error. */
template <readable T>
std::expected<T, Error> lookup(const Config& c, std::string_view key) {
    if (std::optional<T> v = find<T>(c, key)) {
        return *v;
    }
    detail::key_text k(key);
    Error            e;
    if (cf_has(c.raw(), k.c_str())) {
        cf_error_set(e.raw(), CF_E_CONVERT, k.c_str(), 0, "'%s' is a %s", k.c_str(),
                     cf_type_name(cf_type_of(c.raw(), k.c_str())));
    } else {
        cf_error_set(e.raw(), CF_E_KEY, k.c_str(), 0, "'%s' is not set", k.c_str());
    }
    return std::unexpected(e);
}
#endif

} /* namespace configforge */

/* Items is a view: it holds the configuration, is cheap to copy, and
   walks it in order. */
template <> inline constexpr bool std::ranges::enable_view<configforge::Items> = true;

/* std::format("{}", cfg["server.port"]) - the value, by the type the
   contract gave it. */
template <>
struct std::formatter<configforge::Setting> : std::formatter<std::string_view> {
    auto format(const configforge::Setting& s, std::format_context& ctx) const {
        std::string t = configforge::to_text(configforge::value(s.config(), s.key()));
        return std::formatter<std::string_view>::format(t, ctx);
    }
};
#else
#define CF_CPP_EXPECTED 0
#endif /* CF_CPP20 */

namespace cf = configforge;

#endif /* CONFIGFORGE_HPP */
