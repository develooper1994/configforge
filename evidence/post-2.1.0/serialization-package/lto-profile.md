# Statik SDK: LTO açık ve kapalı

Deney, bir GCC/MinsizeRel tüketicisi içindir; ürün varsayılanı veya genel hız iddiası değildir. Taban `47b69a50d1d529dbc9ee06028f6aab4671908c43`, AMD EPYC 9V74, Linux x86-64, GCC 14.2.0, XML kapalı. Aynı C89 tüketici ve giriş; LTO kolunda hem arşiv hem son bağlama LTO ile derlendi. CMake çıktı bayraklarında `-flto=auto`; mikro tüketici `-Os -DNDEBUG` ve LTO kolunda ek `-flto`.

| Ölçüm | LTO kapalı | LTO açık |
|---|---:|---:|
| Kurulu statik `.a` arşivi (bayt) | 294.468 | 1.205.148 |
| Aynı bağlı C89 test programının `size` text alanı (bayt) | 126.684 | 90.648 |
| Aynı bağlı test programının data alanı (bayt) | 6.552 | 2.960 |

Text yaklaşık %28,4 küçük; LTO arşivi yaklaşık 4,1 kat büyük. Son uygulamanın küçülmesi, dağıtılan SDK arşivinin küçülmesi değildir. Arşiv araç zinciri uyumluluğu farklı bir kabul koşuludur; başka derleyici, sürüm, platform veya kurulumla aynı sonucu varsayma.

İki tohum, kısa (20 alan) ve büyük (3.800 alan) JSON nesnesi, her hücrede dokuz sırası karıştırılmış eşli ölçüm, süreç her ölçüm öncesi bir kez ısınıyor. Süreç CPU zamanı, dosya okuma hariç; iki tarafın sayılan skaler ve anahtar/değer tanıkları eşleşti, tam doğruluk testinin yerine geçmez. Kısa profilde eşli medyan −%2,6 ve −%6,8; büyükte +%1,1 ve −%3,1. Hızlanma tüm girdiler için gösterilmedi.

Karar: dağıtılan statik SDK taşınabilir varsayılan olarak kalır. LTO, aynı doğrulanmış araç zinciriyle üretilen son çalıştırılabilir dosya için ölçülen ayrı profil olsun. Windows/macOS/ARM64, daha büyük format ve link uyumluluğu kanıtı olmadan bunu zorunlu yapma.

[Tüketici](bench-lto.c) · [Ham CPU örnekleri](lto-raw.jsonl). Girdiler Python `random.Random(seed)` ile, her 3. alana 32 karakter `Abcdef0123456` kümesinden, diğer alanlara `randrange(999999)`, sırasıyla `k0`… anahtarları ve kompakt JSON. Arşivler için [statik prototip](README.md) komutlarının LTO koluna `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON` ekle. Tek çekirdeğe sabitle; kısa belgede 3.000, büyükte 25 tekrar.
