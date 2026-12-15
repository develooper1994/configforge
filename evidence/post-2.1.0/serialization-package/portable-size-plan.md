# Boyut optimizasyonu: özellik seti, bağlama ve dağıtım

Windows’a özel olmayan tasarım: format/yetenek köklerini derleme zamanında belirle; hedefin yerel bağlayıcısını kullan; kaynak, bağlı program, SDK, paket ve bellek ölçümlerini birbirine karıştırma. Tek ConfigForge çalıştırılabilir dosya hedefi değişmez.

## İlk deney: aynı tüketici, aynı linker GC, farklı özellik seti

Taban `47b69a50d1d529dbc9ee06028f6aab4671908c43`, Linux x86-64, GCC 14.2, MinSizeRel, statik `configforge_serialize`, XML her iki tarafta kapalı, consumer link `--gc-sections`, LTO/strip yok. Aynı dış C89 JSON tüketicisinin çıktısı iki tarafta eşleşti. Biri varsayılan okuyucular; diğeri INI/TOML/YAML/Properties/CBOR/TLV/dotenv kapalı. JSON5 açık çünkü mevcut `CF_WITH_JSON` onu da kaydediyor.

| Ölçüm | Varsayılan | Dar JSON/JSON5 profili |
|---|---:|---:|
| Bağlı tüketici `size` text baytları | 92.189 | 26.371 |
| Bağlı tüketici disk baytları | 119.312 | 42.056 |
| Statik SDK arşiv baytları | 399.740 | 214.306 |

Varsayılan derlemenin son consumer ikilisinde `nm` TOML ve YAML codec simgelerini gösterdi; dar profilde yok, JSON5 iki tarafta da var. [Codec tablosu](https://github.com/develooper1994/configforge/blob/47b69a50d1d529dbc9ee06028f6aab4671908c43/lib/serialize/src/codec.c) etkin codec tanımlayıcılarını adresle referanslıyor; JSON isteyen tüketici, genel seçiciyi bağladığı için tablonun diğer girdileri de canlı. GC mevcut kayıtların etkin özelliklerini kendi başına kaldıramaz. Bu %71,4 text farkı farklı özellik seti; tam ConfigForge için aynı işlevle %71 küçülme iddiası değildir.

## Sonraki iş sırası

1. **Dış tüketiciye profil.** Tam paket varsayılan kalır. Dar tüketici format listesini derlemede seçer; paketin yetenek bildirimi, ABI başlığı, manifests ve tüketici testleri aynı seçimden üretilir. JSON5’i JSON’dan ayırma, okuyucu/yazıcı setlerini ayırma ve doğrudan tek-format C API’si yalnız ölçülen bağımlılık gerektiriyorsa tasarlanır; mevcut uyum sözleşmesi sessizce değişmez.
2. **Aynı özelliklerle gerçek kodu küçült.** Link map/section raporlarıyla hangi kökün işlevi tuttuğunu kaydet. Derleyici ve bağlayıcı kabiliyetlerini probe et. [GNU ld GC](https://www.sourceware.org/binutils/docs/ld/Options.html), [Mach-O dead stripping](https://developer.apple.com/documentation/Xcode/build-settings-reference), [Wasm GC ve export kökleri](https://lld.llvm.org/WebAssembly.html) ve [MSVC /OPT](https://learn.microsoft.com/en-us/cpp/build/reference/opt-optimizations) aynı amaca hizmet eder, aynı bayraklar değildir. ABI/export/callback tablosu, hata davranışı ve üretim güvenlik ayarları korunur.
3. **Derleme matrisi ile seç.** `-O2/-O3/-Os`, desteklenen zincirde LTO, gerekirse temsilî PGO. Önce section-GC ve LTO’nun ayrı ve birleşik etkisini ölç. Hız/RAM/stack ve son ELF/PE/Mach-O/Wasm boyutu ayrı satırlar; yerel ARM64 sunucu ve Cortex-M flash bütçesi dahil. QEMU doğruluk içindir, native hız sayılmaz. Farklı veri türü ve küçük/büyük doküman halkalarında sonuç doğrula.
4. **Dağıtımda ayrı iş.** Debug’a dokunma. Paketin Release kopyasında yerel strip, gerekiyorsa eşleşen debug sembolleri ayrı; arşiv formatı transfer ölçümüdür. Normal taşınabilir SDK arşivine araç zincirine özel LTO zorlamaz. [MSVC /GL/LTCG aynı araç sürümü gerektirir](https://learn.microsoft.com/en-us/cpp/porting/binary-compat-2015-2017).

## Yeniden üretme

Exact tabanda `configforge_serialize` hedefini `MinSizeRel`, `BUILD_SHARED_LIBS=OFF`, `CF_WITH_XML=OFF`, `CF_BUILD_TOOLS=OFF`, `CF_BUILD_TESTING=OFF`, `CF_BUILD_EXAMPLES=OFF`, `CMAKE_C_FLAGS=-ffunction-sections -fdata-sections` ile derle. Dar kolda yukarıdaki yedi `CF_WITH_*` seçeneğini kapat. `tests/consumer/serialize.c` ile doğrudan `.a` bağla (`-std=c89 -Os -DNDEBUG -Wl,--gc-sections,-Map=consumer.map -lm`, ilgili `staged/include` ve `generated` dizinleri). Tanık çıktısını, `nm` format simgelerini, `size` ve `stat` sonuçlarını karşılaştır. Sonuç Windows ya da diğer hedefler için ölçülmedi; hiçbir üretim varsayılanı değişmedi.
