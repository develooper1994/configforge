# ConfigForge benchmarkları / Benchmark index

**Önce sonuç, sonra kanıt.** Burada hız farkı aynı girdi ve aynı çıktı için ölçülür. “%50 daha az süre”, işin yarı sürede bitmesi demektir. Aşağıdaki satırlar bir genel hız sıralaması ya da sürüm vaadi değildir.

**[Format ve veri türüne göre filtrele →](BENCHMARK-FILTERS.md)** · [Etiket kataloğu](benchmark-tags.json). Örneğin [tam sayı](BENCHMARK-FILTERS.md#veri-tam-sayi), [kaçış dizileri](BENCHMARK-FILTERS.md#veri-kacis) veya [XML](BENCHMARK-FILTERS.md#format-xml) sonuçlarına doğrudan git.

| Ne ölçüldü? | Ne çıktı? | Durum |
| --- | --- | --- |
| JSON, 4 MiB düz metin | İkinci ayrıştırmayı atlayan yol %51 daha kısa sürdü. Çok sayıda kısa metinde %34. | [#262 sürüm adayı](https://github.com/develooper1994/configforge/pull/262); aday, yayımlanmış değişiklik değil. |
| JSON, büyük metnin AVX2 denemesi | 4 MiB düz metinde yaklaşık %84 daha kısa sürdü; çalıştırılabilir dosya büyüdü. | Araştırma; varsayılan değil. |
| TOML, küçük metinler ve 2 MiB düz metin | Kısa metinlerde %24–27 daha az CPU süresi. Blok taramayla 2 MiB girdide %86 daha az CPU; tepe bellek kendi referansına göre değişmedi. | Araştırma; sayı ağırlıklı kontrol ve farklı hedefler kesinleşmeden sürüme girmez. |
| TOML, aynı 2 MiB girdide toml++ | Deney 2,43 ms / 7.060 KiB; toml++ 0,78 ms / 8.936 KiB. Rakip bu girdide daha hızlı, bizim deney daha az bellek kullandı. | Tek iş yükü; tüm TOML için sonuç değil. |
| YAML, 4.200 düz metin anahtarı | rapidyaml 2,00–2,09 ms; ConfigForge’un yerleşik okuyucusu 2,76–2,83 ms. Kaçış ağırlıklı girdide yaklaşık başa baş. | [İlk kıyas](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md); yalnız aynı işi yapan dört yol. |
| JSON5, 512 alanlı düz nesne | ConfigForge 0,20–0,22 ms; json5cpp 10,1–14,5 ms. | [JSON5 kıyası](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md); resmî referans ayrı, yalnız ortak değerler. |
| XML, 3.800 metin öğesi | ConfigForge 6,76–7,19 ms; pugixml 1,25–1,33 ms. **Rakip yaklaşık 5,4 kat hızlı.** | [XML kıyası](evidence/2.1.0/large-json-rivals/xml-rival-pilot/README.md); yalnız aynı düz çıktı. |
| CBOR, 2.600 düz alan | ConfigForge 1,06–1,13 ms; TinyCBOR 1,16–1,26 ms; libcbor 1,52–1,54 ms. | [CBOR kıyası](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md); kesin uzunluklu, metin anahtarlı eşleşen haritalar. |
| INI, 2.600 anahtar | ConfigForge 0,93–0,96 ms; inih 1,72–1,76 ms. | [INI kıyası](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md); ortak metin altkümesi, dizi farkları dışarıda. |
| Java Properties, 2.600 ASCII alanı | ConfigForge 1,16–1,66 ms; OpenJDK 4,71–4,83 ms. | [Properties kıyası](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md); duvar süresi, farklı çalışma ortamları. |
| TLV, 8.192 kayıt | ConfigForge 0,43–0,47 ms; sabit düzenli okuyucu 0,022–0,024 ms. **Özel okuyucu açık ara hızlı.** | [TLV kıyası](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md); genel amaçlı rakip değil. |

## Sürüm günlüğü ve ölçüm ortamı

**[Ne değişti, ne öğrendik, hangi donanımda?](evidence/2.1.0/large-json-rivals/VERSION-NOTES.md)** Yayımlanmış sürümle araştırma adayı ayrı. Bu tur: AMD EPYC 9V74, Debian 13 x86-64, GCC/G++ 14.2.0 Release; paylaşımlı bulut. [XML profili](evidence/2.1.0/large-json-rivals/xml-next-probe/README.md) · [Ad indeksi deneyi](evidence/2.1.0/large-json-rivals/xml-index-probe/README.md): büyük benzersiz öğelerde yaklaşık %1,4, tekrarlı kardeşlerde tutarsız; birleşmedi.

## Rakipler kim?

Aday listeye girmek hız puanı almak değildir. Yalnızca **aynı girdiyi doğrulayıp aynı çıktıyı üreten** koşular karşılaştırma tablosuna girer. Rakip seçiminde programlama dili filtre değildir. Dil ve çalışma ortamını yanında yazarız. İlk çalıştırma ile ısınmış koşuyu ayrı ölçeriz; JIT, GC, girdi kopyası veya FFI maliyetini gizlemeyiz.

| Format | İlk kıyaslanacak rakipler |
| --- | --- |
| JSON | [simdjson](https://github.com/simdjson/simdjson), [yyjson](https://github.com/ibireme/yyjson), [RapidJSON](https://github.com/Tencent/rapidjson) |
| JSON5 | [json5cpp](https://github.com/mqnc/json5cpp), [JSON5 referansı](https://github.com/json5/json5), [pyjson5](https://github.com/Kijewski/pyjson5) |
| TOML | [toml++](https://github.com/marzer/tomlplusplus) ve [toml11](https://github.com/ToruNiina/toml11) ölçüldü. [toml-rs](https://github.com/toml-rs/toml) ayrı bir aday. |
| YAML | [LibYAML](https://github.com/yaml/libyaml) ve [libfyaml](https://github.com/pantoniou/libfyaml), ConfigForge içindeki iki alternatif okuyucu. [rapidyaml](https://github.com/biojppm/rapidyaml) bağımsız rakip. |
| XML | [libxml2](https://gitlab.gnome.org/GNOME/libxml2), [pugixml](https://pugixml.org/), [yxml](https://dev.yorhel.nl/yxml). [Expat](https://github.com/libexpat/libexpat), kendi altyapı referansımız. |
| CBOR | [TinyCBOR](https://github.com/intel/tinycbor), [QCBOR](https://github.com/laurencelundblade/QCBOR), [libcbor](https://github.com/PJK/libcbor) |
| INI | [inih](https://github.com/benhoyt/inih), [iniparser](https://github.com/ndevilla/iniparser), [SimpleIni](https://github.com/brofield/simpleini) |
| Java Properties | [OpenJDK](https://github.com/openjdk/jdk/blob/master/src/java.base/share/classes/java/util/Properties.java), [javaproperties](https://docs.rs/javaproperties/latest/javaproperties/), [Apache Commons Configuration](https://commons.apache.org/proper/commons-configuration/userguide/howto_properties.html) |
| TLV | Rakip ancak birebir aynı ikili düzeni okursa geçerli; ilk kıyas o düzene özel referans okuyucuyla. |

## Kodu ve ham veriyi aç

- **[JSON ölçümleri ve yeniden çalıştırma](evidence/2.1.0/large-json-rivals/string-path/README.md)** · [İlk tur](evidence/2.1.0/large-json-rivals/string-path/trial-a.jsonl) · [İkinci tur](evidence/2.1.0/large-json-rivals/string-path/trial-b.jsonl) · [Bağımsız scalar doğrulaması](evidence/2.1.0/large-json-rivals/string-path/holdout-memmove.jsonl).
- **[TOML ölçümleri ve yeniden çalıştırma](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md)** · [Rakiplerle aynı girdi](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/word-vs-rivals.jsonl) · [Deneme A](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/ordered-a.jsonl) · [Deneme B](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/ordered-b.jsonl) · [Doğruluk arşivi ve dışarıda kalanlar](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/vendor-oracle.jsonl).
- **[YAML ölçümleri ve yeniden çalıştırma](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md)** · [Ham A](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/a.jsonl) · [Ham B](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/b.jsonl) · [Eşleşmeyenler dahil doğruluk kontrolü](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/fixtures.jsonl).
- **[Format bazında araştırmalar ve rakipler](evidence/2.1.0/large-json-rivals/format-rival-survey.md)** · Birincil kaynaklar, karşılaştırılacak işlemler, sınırlar ve ölçüm sırası.
- **[Daha eski deneyler ve elenen yöntemler](evidence/2.1.0/large-json-rivals/evolution-lexer/METHOD-LEDGER.md)** · Dışarıda kalan veya tekrarlanmaması gereken denemeler de burada.

## Sonuçları nasıl okumalı?

- **Süre, CPU, tepe bellek ve dosya boyutu ayrı sütunlardır.** Daha hızlı olan daha az bellek kullanmak zorunda değildir. JSON tablosu ısınmış ayrıştırma süresini, TOML tablosu CPU süresini gösterir. Mutlak süreleri formatlar arasında bir sıralamaya çevirmeyin.
- **Hız satırından önce doğruluk gelir.** Tam çıktı ve kabul/ret eşleşmiyorsa deney karşılaştırma dışıdır. Örneğin TOML’da `nan`/ `inf` tür farkları kayda alınır, “hız kazancı” sayılmaz. Sayısal kayıp ve farklı doğrulama kapsamı varsayılan değildir.
- **Yeniden çalıştırılabilir:** Her rapor kullanılan kütüphane sürümüne ve commit'e, derleyiciye, iş yükü/seed ve veri özetlerine, ham tekrar ölçümlerine ve komutlara bağlanır. Tek olumlu sonucu seçmek yerine bütün tekrarları ve belirsiz kontrolleri saklarız. Yerel deney, CI ve yayımlanmış sürüm ayrı statülerdir.
- **JSONL**, her satır bir ölçüm kaydıdır. Makine için ham dosyadır; insan için yukarıdaki kısa tabloyu ve raporların özetini okuyun.

This is the public research-branch index. Method reports and raw data remain in place when claims or candidate status change.

- [XML: metin kopyası ve okuyucu tahsisleri](evidence/2.1.0/large-json-rivals/xml-sink-copy-profile/README.md): iki tohumda ayrı ölçüm, üretim değişikliği yok.

- **[Yeni biçim için performans kontrol listesi](evidence/2.1.0/large-json-rivals/reader-performance-checklist.md)**: başka okuyuculara taşınabilecek dersler, sınırlar ve kabul ölçütleri.
