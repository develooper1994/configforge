# XML: yinelenen ad aramasını azaltma deneyi

**Karar: Birleştirme yok.** Yeni bir çocuk adı zaten arandığında, tablo büyümüyorsa bulunan boş yuva yeniden kullanıldı. Büyüme olduğunda yeniden oluşturulan indeks yeni adı zaten içerdiği için ikinci ekleme atlandı. İki XML geçişi, tampon düzeni, hata önceliği ve yazıcı arayüzü değişmedi. Hız faydası tekrarlanabilir düzeyde değil.

| Girdi | Eşli CPU medyan farkı, seed 246019 / 945360 |
|---|---:|
| 24 düz öğe | +%0,39 / +%0,57 |
| 3.800 benzersiz öğe | −%1,42 / −%1,38 |
| 2.500 kaçış ağırlıklı öğe | −%0,01 / −%1,46 |
| 3.800, yinelenen kardeş grupları | −%3,22 / +%0,93 |

Eksi daha hızlı. Her hücre 13 karıştırılmış eşli ölçüm; ham dağılımların tamamı sıfırı kesiyor. Binary `size` text 239.603 → 239.707 bayt (+104); data ve bss aynı. Taze kabuk ABBA [tepe RSS örnekleri](rss.txt) anlamlı fark göstermedi; işlem seviyesindeki `ru_maxrss` ayrıştırıcı belleğini tek başına ölçmez. Python üzerinden başlatılan zamanlamaların RSS verisi başlatan sürecin yüksek su seviyesinden etkilenebilir; RAM kararı için onu kullanmadık.

**Doğruluk:** 400 ayrı belge × 8 çalışma alanı tahsis limiti (3.200 kıyas), ayrıca 8 zamanlama girdisi. Sıralı tablo/dizi ve metin olayları, değerler, konumlar, ret kodları, mesajlar ve bayt konumları birebir aynı. Örnekler büyüme sınırlarını, tekrar eden kardeşleri, iç içe tabloları, öznitelikleri, UTF-8 metni, ad çakışmalarını ve bozuk kapanış etiketlerini kapsıyor. Bu, genel uygunluk veya başka platform kanıtı değil.

**Ortam:** ConfigForge dev `f74779ccee4a4ada01e7b74e91ede6dcbad031cb5`, Expat 2.9.0, GCC/G++ 14.2.0, Debian 13 x86-64 kernel 6.18.64, Release/CMake; C++ kayıt sürücüsü `-O3 -DNDEBUG`. AMD EPYC 9V74 paylaşımlı VM, görünür CPU 0–8 (ölçüm CPU 5'e bağlı), MemTotal 10.206.448 KiB. Arşiv üye sırası aynı; süre sıcak işlem CPU zamanı, dosya okuma hariç, olay kaydı dahil. Pugixml pilotunun farklı çıktı sözleşmesiyle bu rakamlar birleştirilmez.

Tekrar: tam commit'i aç, bu klasördeki `make.py`, `events.cpp`, `run.py` dosyalarını kaynak kökündeki `report/` altına kopyala. Sonra kaynak kökünde:

```sh
cmake --preset default -B b -DCF_WITH_XML=ON -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build b --target configforge_serialize -j4
python3 report/make.py
taskset -c 5 python3 report/run.py > report/raw.jsonl
size report/base report/probe
```

[Ham CPU tekrarları, tohumlar ve SHA-256](raw.jsonl). Sırada profil üzerinden metni kopyalama/tahsis maliyetini ölçmek var; bu ad optimizasyonunu tekrar koşmak veya iki geçişi kanıtsız kaldırmak yok.
