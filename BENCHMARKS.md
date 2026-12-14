# ConfigForge benchmarkları / Benchmark index

**Önce sonuç, sonra kanıt.** Burada hız farkı aynı girdi ve aynı çıktı için ölçülür. “%50 daha az süre”, işin yarı sürede bitmesi demektir. Aşağıdaki satırlar bir genel hız sıralaması ya da sürüm vaadi değildir.

| Ne ölçüldü? | Ne çıktı? | Durum |
| --- | --- | --- |
| JSON, 4 MiB düz metin | İkinci ayrıştırmayı atlayan yol %51 daha kısa sürdü. Çok sayıda kısa metinde %34. | [#262 sürüm adayı](https://github.com/develooper1994/configforge/pull/262); aday, yayımlanmış değişiklik değil. |
| JSON, büyük metnin AVX2 denemesi | 4 MiB düz metinde yaklaşık %84 daha kısa sürdü; çalıştırılabilir dosya büyüdü. | Araştırma; varsayılan değil. |
| TOML, küçük metinler ve 2 MiB düz metin | Kısa metinlerde %24–27 daha az CPU süresi. Blok taramayla 2 MiB girdide %86 daha az CPU; tepe bellek kendi referansına göre değişmedi. | Araştırma; sayı ağırlıklı kontrol ve farklı hedefler kesinleşmeden sürüme girmez. |
| TOML, aynı 2 MiB girdide toml++ | Deney 2,43 ms / 7.060 KiB; toml++ 0,78 ms / 8.936 KiB. Rakip bu girdide daha hızlı, bizim deney daha az bellek kullandı. | Tek iş yükü; tüm TOML için sonuç değil. |
| YAML, 4.200 düz metin anahtarı | rapidyaml 2,00–2,09 ms; ConfigForge’un yerleşik okuyucusu 2,76–2,83 ms. Kaçış ağırlıklı girdide yaklaşık başa baş. | [İlk kıyas](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md); yalnız aynı işi yapan dört yol. |
| CBOR, XML, JSON5, INI, Java Properties ve TLV | Adaylar, yayınlar ve eşdeğer iş ölçütleri aşağıda. | Bu sayfada henüz rakip hız puanı yok. |

## Rakipler kim?

Aday listeye girmek hız puanı almak değildir. Yalnızca **aynı girdiyi doğrulayıp aynı çıktıyı üreten** koşular karşılaştırma tablosuna girer.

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
