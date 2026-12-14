# ConfigForge: ölçülen optimizasyonlar ve sıradaki deneyler

## Karar

En güvenilir kazanç, aynı baytları ikinci kez okumamaktan geliyor.
Tam genişlikteki TOML 2/8/16 yolu bu yüzden ayrı bir doğruluk düzeltmesi
ve iyi bir performans adayı. SIMD, iki 32 bit kelime ve otomatik seçim
tek başına hız garantisi değil. Bu rapor hiçbir sürüm varsayılanını
değiştirmiyor ve bir yayın onayı değil.

## Ölçülen kazanımlar

| İş yükü | Sonuç | Ne ile karşılaştırıldı? |
|---|---|---|
| Karma JSON/TOML | %17,79 daha az CPU | Aynı karma yürütülebilirde önceki kendi referansımız |
| Geniş tam sayı ve TOML tabanları ağırlıklı karma | %23,95 daha az CPU | Aynı önceki referans; medyan tepe RSS aynı |
| Üssüz kısa JSON ondalıkları | Bağımsız turda %4,76 daha az CPU | Önceki JSON dizi imleci |
| Uzun TOML 2/8/16 sayıları, bu rapordaki dört panel | %37–41 daha az CPU | Eski iki geçişli TOML okuyucu |
| Kısa TOML 2/8/16 sayıları, bu rapordaki dört panel | Medyanlar %11–18 daha az CPU | Eski okuyucu; tüm paneller tek başına kesin değil |

[İlk karma çalışma](../../mixed-format-composition/README.md) GCC 16.2
ve AMD EPYC 9V74 üzerinde. Kısa/ondalık karma kontrolde +%3,33 CPU
medyanı vardı, aralık iki yönü de kapsıyordu. [JSON imleci ve mantis](../../mantissa-cursor/README.md)
belirli girdilerde kazandırdı fakat yyjson aynı çıktı sözleşmesini
karşıladığı ölçülen ailelerde daha az CPU kullandı. Bazı ölçümlerde
ConfigForge'un tepe belleği yyjson DOM yolundan düşüktü; bütün kütüphane
veya her iş yükü için geçerli bir iddia değildir.

## Bu turda kapatılan açık

Aynı x86-64 üzerinde ve aynı 64 bit yolunu seçmesine rağmen, ilk
`auto` uygulaması geniş tabanlı TOML girdisinde taşınabilir adaya göre
iki eşleştirilmiş panelde +%6,80 ve +%15,85 CPU harcadı. Bunun tek
sebebinin maliyetini ayırmadık. Ancak x86-64 derleme hedefi `auto`
için zaten yalnızca taşınabilir yolu seçebildiğinden, probe ve alternatif
yol artık bu derlemede hiç üretilmiyor. Sonuç: `auto` ile taşınabilir
kıyaslayıcının hem TOML nesne dosyası hem bütün yürütülebiliri
**bayt bayt aynı**. Kıyaslayıcıların SHA256 değeri:

`c6f4571135d6bb0e301b86cd649a4bbc889802e53c546f1423fe29dd21288411`

Aynı makine kodunun ayrı zamanlamalarında da fark ölçülebildi; bu
makine gürültüsünü gösterir, kod etkisini değil. Kısa ondalık TOML
kontrolü hâlâ genelleme yapacak hassasiyette değil. x86-64 üzerinde
zorla iki 32 bit parça seçmeyi gerektiren bir kazanç yok. ARMv7
little-endian otomatik seçim ve PowerPC big-endian yanlış-sıra geri
dönüşü QEMU'da yeniden geçti: her birinde 2.350 kesin sayı ve 30 ret.
QEMU, ARM donanımının hızını ölçmez.

İzole son kontrol: Debian GCC 14.2, AMD EPYC 9V74, tek sabit mantıksal
çekirdek; iki ilk ve iki yeni tohumlu takip paneli; panel/iş yükü
başına dokuz eşleştirilmiş tur, karıştırılmış yürütme sırası.
35 ms CPU ısınması hariç; her ölçüm en az 105 ms süreç CPU'su.
Veri belleğe yüklenmişti; disk ve süreç başlangıcı ölçüm dışı.
Her karşılaştırmada dört yol aynı girdiyi ve sayısal tür/değer
özeti eşitliğini doğruladı. Eşit özete sahip ilk/eski okuyucu
sınırını aşan girdiler bu hıza katılmadı.
[İlk ham ölçümler](before-fold.json) ve [yeni tohumlu tekrarlar](after-fold.json).

Tekrar için adayın kaynak ağacını `src/`, karşılaştırılan özgün TOML
kaynağını içeren `89e093e00bbc8ec52108ba79eff183ca7682001f` ağacını
`clean/` olarak çıkar. [Üst rapordaki](../README.md) yapılandırmalarla
`test-x86_64-portable-auto-OFF`, `test-x86_64-auto-auto-ON` ve
`test-x86_64-word32-little-OFF` statik arşivlerini üret.
Alt dizinde `python3 build.py` ve `python3 run.py` çalıştır.
Takip paneli aynı sürücüde `14629*panel` yerine `141629*panel` seed
sabitini kullanır. İlk `auto` davranışı başlangıç
`1de508ab4b6a6547a1806f085b78e2328e5f11ee` adayındadır.

## Sırada

1. **Kazananı güvenle taşı.** 39 basamak doğruluğunu bağımsız değişiklik
   olarak değerlendir; yanlış değer, yuvarlama, hata yeri ve hata
   önceliği için mevcut tam testleri çalıştır. Gerçek ARMv7/ARM64
   üzerinde iki kelime, referans ve sabit hedefi eşit girdide ölç.
2. **Rakip farkını açıklayan işe dön.** [Profilde](../../numeric-stage-fusion/README.md)
   kısa üslü JSON'da örneklerin %43–48'i rakam tarama/sözdizimi/üs,
   %12–13'ü kesin dönüşümdeydi. Önce imleç ile rakam/üs taramasını
   daha iyi birleştiren bir aday; ayrı kısa-üs, uzun-üs, üssüz ve
   biçimlendirilmiş kontroller. Aynı tip, sıra, hata ve IEEE-754
   sonuçlarını korumayan yollar karşılaştırmaya girmez.
3. **Çok sayıda küçük belgeyi ve diğer formatları ayrı ölç.**
   İlk ayrıştırma ve ısınmış tekrarı ayır; ardından isteğe bağlı
   toplu sayı tesliminde çağrı/bellek maliyetini ölç. CSV, YAML, CBOR
   ve TOML için ortak kabul ölçüleri, ama ayrı veri sınıfları ve
   ayrı sıcak noktalar. JSON başarısı diğer biçimlere yazılmaz.
4. **CI ölçümünü kalıcı ve ucuz tut.** Her PR'da kısa doğruluk ve
   duman testi; sabit makinede periyodik tam profil. CPU, duvar
   süresi, p95, tepe RSS ve binary boyutu birlikte kaydedilir.
   Gürültüden yüksek ve tekrarlanan gerileme incelemeye düşer;
   bilinçli özellik maliyeti ve gerçek gerileme ayrı raporlanır.
