# Benchmark değişiklik günlüğü

Sonuçların iki ayrı durumu var: **yayımlanmış sürüm** ve **araştırma / aday**.
Bir dalda ölçülen sonucu yayımlanmış sürüme yazmayız. Sağlıklı kıyasın
olmadığı sürümde bunu açıkça yazarız.

## v2.0.0: yayımlanmış sürüm

[Sürüm kaydı](https://github.com/develooper1994/configforge/releases/tag/v2.0.0).
Bu araştırma kampanyasında v2.0.0 aynı yeni testlerle yeniden ölçülmedi.
Aşağıdaki aday farkları v2.0.0'a karşı kazanım olarak okunmamalı.

## 2.1.0 aday araştırması: 14 Aralık 2026

| Ne değişti veya denendi? | Ne öğrendik? | Karar |
| --- | --- | --- |
| JSON’da doğrulanmış düz metnin ikinci ayrıştırmasını kaldırdık. | Uzun düz metinde %51, kısa metin ağırlıklı işte %34 daha kısa süre; sayı ve kaçış kontrolleri kararsız. | [#262](https://github.com/develooper1994/configforge/pull/262) aday. Yayınlanmış sürüm değil. |
| TOML’da ikinci geçişi kaldırdık, sonra düz metin için kelime boyutlu blok taradık. | Uzun metinde %86 daha az CPU, ama toml++ aynı 2 MiB işte hâlâ yaklaşık 3,1 kat hızlı. | Araştırma. Sayısal kontroller ve hedef mimariler açık. |
| YAML’da aynı metin çıktısını dört okuyucudan aldık. | rapidyaml büyük düz testte önde; kaçış ağırlıklı test başa baş. 50 seçili resmî vakanın 25'i ortak. | Uyuşmayanlar zaman sıralamasında yok. |
| JSON5, CBOR, INI, Properties, XML ve TLV pilotlarını ekledik. | Dar ortak işlerde sonuçlar formata göre değişiyor: XML’de pugixml açık ara önde; TLV'de sabit düzenli referans çok daha hızlı. | Tüm formatları veya sürümü tek yüzdelik skorla özetlemiyoruz. |
| XML’de zaten metin olarak işaretlenmiş öğeyi tekrar taramamayı denedik. | Aynı sonuçlara rağmen kazanç tekrarlanmadı; bir büyük kontrol yavaşladı. | Elendi. Sonraki aday: ad indeksindeki aramalar ve veri hareketi. |
| XML ad indeksinde ikinci aramayı ve büyüme sonrası yeniden eklemeyi kaldırdık. | 3.200 doğruluk kıyası + zamanlama girdileri birebir; ölçümler gürültüden ayrışmadı, text +104 B. | [Araştırma dalında kayıt](xml-index-probe/README.md); sürüme alınmadı. |

## Her yeni sürüm kaydının içeriği

Gerçek sürüm etiketi ve tam commit; aynı girdiye karşı önceki sürüm; hangi
algoritmanın/varsayılanın değiştiği; mutlak zaman ve fark (gerekirse belirsizlik);
kaybeden ve eşleşmeyen testler; çıkarılan ders; sonraki karar. Ham tekrarlar,
test tohumu, rakip sürümü, girdi/çıktı özeti ve komutlar sonuçla birlikte
kalır. Bir eşik, test veya araç değiştiyse bunun önceki sonuçları etkileyip
etkilemediği ayrıca belirtilir.

### Ölçüm ortamı

Son yerel pilotlar AMD EPYC 9V74 üzerinde, Linux x86-64 bulut ortamında
yapıldı. Bu kayıt için Debian 13, Linux 6.18.64, GCC/G++ 14.2.0, Release
`-O3 -DNDEBUG`, görülebilen mantıksal CPU'lar 0–8 ve ortamın `MemTotal`
değeri yaklaşık 9,7 GiB. Paylaşımlı makine; 80 çekirdeğin tamamı bu
teste ayrılmış değil. Komutlar mümkün olduğunda bir mantıksal CPU'ya
sabitlendi; kullanılan çekirdek, tekrar ve ısınma koşulları her raporda.
MemTotal **testte kullanılan tepe bellek değildir**. RSS ölçülmediyse o
sütun boş kalır. ARM/QEMU doğruluğu yerel ARM performansı olarak
yazılmaz. Farklı araç zinciri ve hedef sürümlerin sonuçları ayrı tutulur.

### 15 Aralık: XML kopyalama ve iki okuma geçişi

[Ölçüm ve ham veriler](xml-sink-copy-profile/README.md). Bu bir sürüm değişikliği değil. İki tohumda hedefe ek kopya koymanın maliyeti ayrı ölçüldü; bu fark rakip açığını tek başına açıklamıyor. Uzun metinli örnekte ikinci geçiş, geri çağrılar dahil toplam CPU'nun yaklaşık %66'sı. Sonraki aday bu geçişteki metin işine odaklanacak. AMD EPYC 9V74, Debian 13, GCC 14.2 Release ve Expat 2.9.0.
