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

## `strip`: disk boyutu, kod boyutundan ayrı

Aynı Linux x86-64 MinSizeRel çalıştırılabilir dosyalarının kopyalarında GNU strip 2.44 kullanıldı. Arşivlere ve özgün dosyalara dokunulmadı.

| Son program | İşlem yok | `--strip-debug` | `--strip-unneeded` |
|---|---:|---:|---:|
| LTO kapalı | 163.488 B | 162.432 B | 142.520 B |
| LTO açık | 114.224 B | 114.056 B | 101.432 B |

`--strip-unneeded` aynı ikilinin disk boyutunu sırasıyla %12,8 ve %11,2 azalttı. `size` text/data/bss ve `readelf -Wl` ile dört LOAD bölümünün dosya baytları değişmedi. Dört JSON girdisinde altı varyantın sayısal tanıkları 24/24 eşleşti; hız ölçülmedi. Önceki %28,4, bu tabloya değil LTO’nun text etkisine aittir.

Tekrar: her iki ikilinin kopyalarını al, `strip --strip-debug` ve `strip --strip-unneeded` seçeneklerini ayrı kopyalara uygula; `stat -c %s`, `size`, `readelf -Wl` ve aynı JSON tüketici tanığını karşılaştır. Dağıtım tercihinde, ayrı debug dosyası varsa yayımlanan ELF ile eşleştirilip korunur. [GNU binutils debug ayırma kılavuzu](https://www.sourceware.org/binutils/docs/binutils/objcopy.html).
