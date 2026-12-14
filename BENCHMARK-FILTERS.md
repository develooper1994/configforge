# Benchmark filtreleri

[Genel benchmark tablosu](BENCHMARKS.md) · [Makinece okunabilir etiket kataloğu](benchmark-tags.json)

Format dosyanın nasıl kodlandığını, veri türü ölçülen içeriği söyler. Örneğin **TOML** ile **tam sayı** farklı etiketlerdir. Bir deney birden fazla listede görünebilir; bu, aynı ölçümün birden fazla kez yapıldığı ya da her bileşenin ayrı ölçüldüğü anlamına gelmez. Yalnız doğruluk vakaları ve elenen deneyler hız sırasına girmez.

**Formata göre**: [JSON (5)](#format-json) · [JSON5 (2)](#format-json5) · [TOML (3)](#format-toml) · [YAML (1)](#format-yaml) · [XML (2)](#format-xml) · [CBOR (1)](#format-cbor) · [INI (1)](#format-ini) · [Java Properties (1)](#format-properties) · [TLV (1)](#format-tlv)

**Veri türüne göre**: [Düz metin (11)](#veri-duz-metin) · [Çok sayıda kısa metin (3)](#veri-kisa-metin) · [Unicode / UTF-8 (7)](#veri-unicode) · [Kaçış dizileri (6)](#veri-kacis) · [Tam sayı (8)](#veri-tam-sayi) · [Ondalık sayı (5)](#veri-ondalik) · [Bilimsel gösterim (3)](#veri-bilimsel) · [2, 8 ve 16 tabanı (1)](#veri-diger-tabanlar) · [Mantıksal değer (2)](#veri-mantiksal) · [Karma içerik (4)](#veri-karma) · [Doğruluk ve ret kontrolleri (5)](#veri-gecerlilik)

## Formata göre sonuçlar

### format-json

**JSON**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [JSON: doğrulanmış düz metin ve çok sayıda kısa değer](evidence/2.1.0/large-json-rivals/string-path/README.md) | [Düz metin](#veri-duz-metin), [Çok sayıda kısa metin](#veri-kisa-metin), [Unicode / UTF-8](#veri-unicode), [Doğruluk ve ret kontrolleri](#veri-gecerlilik) | Sürüm adayı #262 |
| [JSON: AVX2 ile uzun metin, kaçış ve kısa metin kontrolleri](evidence/2.1.0/large-json-rivals/string-path/README.md) | [Düz metin](#veri-duz-metin), [Çok sayıda kısa metin](#veri-kisa-metin), [Unicode / UTF-8](#veri-unicode), [Kaçış dizileri](#veri-kacis) | Araştırma |
| [JSON: geniş 64 bit tam sayılar, ilk ve ısınmış çalıştırma](evidence/2.1.0/large-json-rivals/first-warm-radix/README.md) | [Tam sayı](#veri-tam-sayi) | Araştırma |
| [JSON: kısa ondalıklar; tam sayı ve üslü sayı kontrolleri](evidence/2.1.0/large-json-rivals/mantissa-cursor/README.md) | [Ondalık sayı](#veri-ondalik), [Tam sayı](#veri-tam-sayi), [Bilimsel gösterim](#veri-bilimsel), [Doğruluk ve ret kontrolleri](#veri-gecerlilik) | Araştırma |
| [JSON: bilimsel gösterim ve üs ayrıştırma aşamaları](evidence/2.1.0/large-json-rivals/numeric-stage-fusion/README.md) | [Bilimsel gösterim](#veri-bilimsel), [Ondalık sayı](#veri-ondalik) | Araştırma |

### format-json5

**JSON5**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [JSON5: düz nesnede karma alanlar ve uzun metin](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md) | [Düz metin](#veri-duz-metin), [Tam sayı](#veri-tam-sayi), [Ondalık sayı](#veri-ondalik), [Karma içerik](#veri-karma) | Rakip pilotu |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [Tam sayı](#veri-tam-sayi), [Ondalık sayı](#veri-ondalik), [Bilimsel gösterim](#veri-bilimsel), [Kaçış dizileri](#veri-kacis), [Doğruluk ve ret kontrolleri](#veri-gecerlilik) | Yalnız doğruluk; hız sırası yok |

### format-toml

**TOML**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [TOML: büyük düz metin, kısa metin ve kaçış ağırlıklı değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [Düz metin](#veri-duz-metin), [Çok sayıda kısa metin](#veri-kisa-metin), [Unicode / UTF-8](#veri-unicode), [Kaçış dizileri](#veri-kacis) | Rakip pilotu + araştırma |
| [TOML: geniş ikili, sekizli ve onaltılı tam sayılar](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [Tam sayı](#veri-tam-sayi), [2, 8 ve 16 tabanı](#veri-diger-tabanlar), [Doğruluk ve ret kontrolleri](#veri-gecerlilik) | Doğruluk adayı #261 + rakip pilotu |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [Düz metin](#veri-duz-metin), [Tam sayı](#veri-tam-sayi), [Ondalık sayı](#veri-ondalik), [Mantıksal değer](#veri-mantiksal), [Karma içerik](#veri-karma) | Rakip pilotu |

### format-yaml

**YAML**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [YAML: düz metin alanları ve yoğun kaçış dizileri](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md) | [Düz metin](#veri-duz-metin), [Unicode / UTF-8](#veri-unicode), [Kaçış dizileri](#veri-kacis), [Doğruluk ve ret kontrolleri](#veri-gecerlilik) | Rakip pilotu |

### format-xml

**XML**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [XML: UTF-8 öğe metni ve XML kaçışları](evidence/2.1.0/large-json-rivals/xml-rival-pilot/README.md) | [Düz metin](#veri-duz-metin), [Unicode / UTF-8](#veri-unicode), [Kaçış dizileri](#veri-kacis) | Rakip pilotu |
| [XML: ilk taramada tekrar kontrolünü atlama denemesi](evidence/2.1.0/large-json-rivals/xml-next-probe/README.md) | [Düz metin](#veri-duz-metin), [Unicode / UTF-8](#veri-unicode), [Kaçış dizileri](#veri-kacis) | Elenen deney |

### format-cbor

**CBOR**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [CBOR: aynı haritada metin ve işaretli 64 bit tam sayılar](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [Düz metin](#veri-duz-metin), [Unicode / UTF-8](#veri-unicode), [Tam sayı](#veri-tam-sayi), [Karma içerik](#veri-karma) | Rakip pilotu |

### format-ini

**INI**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [INI: bölümlü metin anahtarları ve değerleri](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [Düz metin](#veri-duz-metin) | Rakip pilotu |

### format-properties

**Java Properties**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [Java Properties: ASCII metin anahtarları ve değerleri](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [Düz metin](#veri-duz-metin) | Rakip pilotu; farklı çalışma ortamı |

### format-tlv

**TLV**

| Deney | Veri türleri | Durum |
| --- | --- | --- |
| [TLV: sabit düzende 32 bit tam sayı ve mantıksal değer](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [Tam sayı](#veri-tam-sayi), [Mantıksal değer](#veri-mantiksal), [Karma içerik](#veri-karma) | Sabit düzen referansı; genel rakip değil |

## Veri türüne göre sonuçlar

### veri-duz-metin

**Düz metin**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: doğrulanmış düz metin ve çok sayıda kısa değer](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Sürüm adayı #262 |
| [JSON: AVX2 ile uzun metin, kaçış ve kısa metin kontrolleri](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: düz nesnede karma alanlar ve uzun metin](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md) | [JSON5](#format-json5) | Rakip pilotu |
| [TOML: büyük düz metin, kısa metin ve kaçış ağırlıklı değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Rakip pilotu + araştırma |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [TOML](#format-toml) | Rakip pilotu |
| [YAML: düz metin alanları ve yoğun kaçış dizileri](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md) | [YAML](#format-yaml) | Rakip pilotu |
| [XML: UTF-8 öğe metni ve XML kaçışları](evidence/2.1.0/large-json-rivals/xml-rival-pilot/README.md) | [XML](#format-xml) | Rakip pilotu |
| [XML: ilk taramada tekrar kontrolünü atlama denemesi](evidence/2.1.0/large-json-rivals/xml-next-probe/README.md) | [XML](#format-xml) | Elenen deney |
| [CBOR: aynı haritada metin ve işaretli 64 bit tam sayılar](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [CBOR](#format-cbor) | Rakip pilotu |
| [INI: bölümlü metin anahtarları ve değerleri](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [INI](#format-ini) | Rakip pilotu |
| [Java Properties: ASCII metin anahtarları ve değerleri](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [Java Properties](#format-properties) | Rakip pilotu; farklı çalışma ortamı |

### veri-kisa-metin

**Çok sayıda kısa metin**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: doğrulanmış düz metin ve çok sayıda kısa değer](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Sürüm adayı #262 |
| [JSON: AVX2 ile uzun metin, kaçış ve kısa metin kontrolleri](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Araştırma |
| [TOML: büyük düz metin, kısa metin ve kaçış ağırlıklı değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Rakip pilotu + araştırma |

### veri-unicode

**Unicode / UTF-8**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: doğrulanmış düz metin ve çok sayıda kısa değer](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Sürüm adayı #262 |
| [JSON: AVX2 ile uzun metin, kaçış ve kısa metin kontrolleri](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Araştırma |
| [TOML: büyük düz metin, kısa metin ve kaçış ağırlıklı değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Rakip pilotu + araştırma |
| [YAML: düz metin alanları ve yoğun kaçış dizileri](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md) | [YAML](#format-yaml) | Rakip pilotu |
| [XML: UTF-8 öğe metni ve XML kaçışları](evidence/2.1.0/large-json-rivals/xml-rival-pilot/README.md) | [XML](#format-xml) | Rakip pilotu |
| [XML: ilk taramada tekrar kontrolünü atlama denemesi](evidence/2.1.0/large-json-rivals/xml-next-probe/README.md) | [XML](#format-xml) | Elenen deney |
| [CBOR: aynı haritada metin ve işaretli 64 bit tam sayılar](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [CBOR](#format-cbor) | Rakip pilotu |

### veri-kacis

**Kaçış dizileri**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: AVX2 ile uzun metin, kaçış ve kısa metin kontrolleri](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [JSON5](#format-json5) | Yalnız doğruluk; hız sırası yok |
| [TOML: büyük düz metin, kısa metin ve kaçış ağırlıklı değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Rakip pilotu + araştırma |
| [YAML: düz metin alanları ve yoğun kaçış dizileri](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md) | [YAML](#format-yaml) | Rakip pilotu |
| [XML: UTF-8 öğe metni ve XML kaçışları](evidence/2.1.0/large-json-rivals/xml-rival-pilot/README.md) | [XML](#format-xml) | Rakip pilotu |
| [XML: ilk taramada tekrar kontrolünü atlama denemesi](evidence/2.1.0/large-json-rivals/xml-next-probe/README.md) | [XML](#format-xml) | Elenen deney |

### veri-tam-sayi

**Tam sayı**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: geniş 64 bit tam sayılar, ilk ve ısınmış çalıştırma](evidence/2.1.0/large-json-rivals/first-warm-radix/README.md) | [JSON](#format-json) | Araştırma |
| [JSON: kısa ondalıklar; tam sayı ve üslü sayı kontrolleri](evidence/2.1.0/large-json-rivals/mantissa-cursor/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: düz nesnede karma alanlar ve uzun metin](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md) | [JSON5](#format-json5) | Rakip pilotu |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [JSON5](#format-json5) | Yalnız doğruluk; hız sırası yok |
| [TOML: geniş ikili, sekizli ve onaltılı tam sayılar](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Doğruluk adayı #261 + rakip pilotu |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [TOML](#format-toml) | Rakip pilotu |
| [CBOR: aynı haritada metin ve işaretli 64 bit tam sayılar](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [CBOR](#format-cbor) | Rakip pilotu |
| [TLV: sabit düzende 32 bit tam sayı ve mantıksal değer](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [TLV](#format-tlv) | Sabit düzen referansı; genel rakip değil |

### veri-ondalik

**Ondalık sayı**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: kısa ondalıklar; tam sayı ve üslü sayı kontrolleri](evidence/2.1.0/large-json-rivals/mantissa-cursor/README.md) | [JSON](#format-json) | Araştırma |
| [JSON: bilimsel gösterim ve üs ayrıştırma aşamaları](evidence/2.1.0/large-json-rivals/numeric-stage-fusion/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: düz nesnede karma alanlar ve uzun metin](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md) | [JSON5](#format-json5) | Rakip pilotu |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [JSON5](#format-json5) | Yalnız doğruluk; hız sırası yok |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [TOML](#format-toml) | Rakip pilotu |

### veri-bilimsel

**Bilimsel gösterim**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: kısa ondalıklar; tam sayı ve üslü sayı kontrolleri](evidence/2.1.0/large-json-rivals/mantissa-cursor/README.md) | [JSON](#format-json) | Araştırma |
| [JSON: bilimsel gösterim ve üs ayrıştırma aşamaları](evidence/2.1.0/large-json-rivals/numeric-stage-fusion/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [JSON5](#format-json5) | Yalnız doğruluk; hız sırası yok |

### veri-diger-tabanlar

**2, 8 ve 16 tabanı**

| Deney | Format | Durum |
| --- | --- | --- |
| [TOML: geniş ikili, sekizli ve onaltılı tam sayılar](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Doğruluk adayı #261 + rakip pilotu |

### veri-mantiksal

**Mantıksal değer**

| Deney | Format | Durum |
| --- | --- | --- |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [TOML](#format-toml) | Rakip pilotu |
| [TLV: sabit düzende 32 bit tam sayı ve mantıksal değer](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [TLV](#format-tlv) | Sabit düzen referansı; genel rakip değil |

### veri-karma

**Karma içerik**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON5: düz nesnede karma alanlar ve uzun metin](evidence/2.1.0/large-json-rivals/json5-rival-pilot/README.md) | [JSON5](#format-json5) | Rakip pilotu |
| [TOML: karma metin, tam sayı, ondalık ve mantıksal değerler](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/confirmed-a.jsonl) | [TOML](#format-toml) | Rakip pilotu |
| [CBOR: aynı haritada metin ve işaretli 64 bit tam sayılar](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [CBOR](#format-cbor) | Rakip pilotu |
| [TLV: sabit düzende 32 bit tam sayı ve mantıksal değer](evidence/2.1.0/large-json-rivals/flat-cbor-ini-properties-tlv/README.md) | [TLV](#format-tlv) | Sabit düzen referansı; genel rakip değil |

### veri-gecerlilik

**Doğruluk ve ret kontrolleri**

| Deney | Format | Durum |
| --- | --- | --- |
| [JSON: doğrulanmış düz metin ve çok sayıda kısa değer](evidence/2.1.0/large-json-rivals/string-path/README.md) | [JSON](#format-json) | Sürüm adayı #262 |
| [JSON: kısa ondalıklar; tam sayı ve üslü sayı kontrolleri](evidence/2.1.0/large-json-rivals/mantissa-cursor/README.md) | [JSON](#format-json) | Araştırma |
| [JSON5: −0, üslü sayı, geniş tamsayı, NaN/Infinity ve sözdizimi farkları](evidence/2.1.0/large-json-rivals/json5-rival-pilot/policy.jsonl) | [JSON5](#format-json5) | Yalnız doğruluk; hız sırası yok |
| [TOML: geniş ikili, sekizli ve onaltılı tam sayılar](evidence/2.1.0/large-json-rivals/toml-string-and-rivals/README.md) | [TOML](#format-toml) | Doğruluk adayı #261 + rakip pilotu |
| [YAML: düz metin alanları ve yoğun kaçış dizileri](evidence/2.1.0/large-json-rivals/yaml-rival-pilot/README.md) | [YAML](#format-yaml) | Rakip pilotu |

### İki filtreyi birden kullanmak

Örneğin **TOML + tam sayı** için:

```sh
jq -r '.cases[] | select(.format == "toml" and (.tags | index("tam-sayi"))) | [.title, .report] | @tsv' benchmark-tags.json
```

Bu dosyalar yalnızca benchmark kataloğudur; ürünün dosya söz dizimini, tür sistemini veya sürüm varsayılanlarını değiştirmez. Yeni deneyde formatı ve içerik türlerini ayrı gir; rapor yolunu ve kanıtın durumunu koru.
