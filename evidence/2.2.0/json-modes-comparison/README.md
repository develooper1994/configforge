# ConfigForge: dört temel JSON okuma modu ve üç hibrit aday

16 Aralık 2026. **Dört temel modu ayrı tut. İstenen alanlar belliyse
seçici okumayı tercih et; sık sorgulanan etkin yapılandırma değerlerine
türlenmiş önbellek adayını koru. Gecikmeli metni şimdilik ürünleştirme.**
Bu rapor bir sürüm ya da varsayılan değişikliği değildir.
[#291](https://github.com/develooper1994/configforge/pull/291) dört temel
modu ayrı deney seçenekleri olarak korur.

## Aynı iş yükünde sonuçlar

Hücreler **ilk sonuç / ilk sonuç ve 128 sıcak sorgu** için medyan CPU
süresi (ms). İlk süre kaynak okuması, tam doğrulama ve kopya/indeks
kurulumunu içerir; stdout yazımı dahil değildir. İki alan istenen koşuda
sıcak sorgular 64 sayı ve 64 metin isteğinden oluşur.

| Girdi | DOM | SAX | Seçici | Aralık indeksi | Türlenmiş | Gecikmeli parça | Gecikmeli kaynak |
|---|---:|---:|---:|---:|---:|---:|---:|
| Küçük, iki alan | 0,011 / 0,013 | 0,009 / 0,010 | 0,008 / 0,009 | 0,028 / 0,061 | 0,009 / 0,010 | 0,009 / 0,010 | 0,008 / 0,009 |
| Çok sayıda düz metin | 6,496 / 6,497 | 5,041 / 5,042 | 5,077 / 5,078 | 5,740 / 5,777 | 5,099 / 5,100 | 5,014 / 5,015 | 5,014 / 5,015 |
| Kaçış yoğun, yalnız sayı | 65,878 / 65,879 | 64,355 / 64,356 | 32,413 / 32,414 | 33,022 / 33,051 | 31,947 / 31,948 | 33,812 / 33,813 | 31,688 / 31,689 |
| Küçük kaynak, uzun metin | 1,223 / 1,224 | 1,142 / 1,142 | 1,186 / 1,186 | 1,252 / 34,881 | 1,163 / 1,163 | 1,189 / 1,190 | 1,126 / 1,127 |
| Büyük kaynak, az alan | 4,665 / 4,666 | 4,228 / 4,230 | 3,788 / 3,789 | 3,987 / 44,975 | 3,733 / 3,733 | 3,895 / 3,896 | 3,709 / 3,710 |
| Kaynak ve metin 256 KiB üstü | 5,020 / 5,021 | 4,871 / 4,872 | 5,047 / 5,048 | 5,029 / 150,791 | 4,929 / 4,930 | 4,811 / 4,812 | 4,976 / 4,977 |

- **Seçici okuma:** Kaçış yoğun veriden tek sayı isterken 64,4 ms yerine
  32,4 ms: yaklaşık **%50 daha az CPU**. Tam doğrulama korundu; ilgisiz
  metin tekrar çözümlenmedi. Düz metinde SAX ile süre neredeyse aynı.
- **DOM ve SAX:** Düz metinli büyük girdide tepe RSS **6,30 MiB** DOM,
  **3,17 MiB** SAX, **3,16 MiB** seçici. DOM tüm ağacı kullanılabilir
  bırakır; diğerleri bunu sunmaz. İş tüm olayları isterse SAX, keyfî
  alt ağaçlara erişim isterse DOM ayrı ihtiyaçları karşılar.
- **Aralık indeksi:** İlk tam doğrulamadan sonra özel geçici dosyada
  kopya tutar. Uzun metin her sorguda yeniden çözülüyorsa pahalı:
  yaklaşık 151 ms, seçicide 5 ms. Dosya boyutu RSS değildir;
  ayrı kaydedildi. Bu bir fiziksel disk ölçümü değil.
- **Gecikmeli metin:** Küçük kaynakta ilk metin isteğine yaklaşık
  **0,53–0,55 ms** taşıdı. O istek öncesinde yalnız parçayı tutmak
  ~83 KB, tüm kaynağı tutmak ~113 KB, doğrudan seçici okuma ~42 KB
  tuttu. Büyük kaynakta yalnız parça ~99 KB, doğrudan seçici ~49 KB.
  Her aday kendi 256 KiB sınırında doğrudan kopyaya döndü. Bu
  iş yüklerinde genel varsayılan olmalarını destekleyen kazanç yok.
- **Türlenmiş:** Ham JSON seçici sonucu zaten türlenmiş. Tabloyu iki
  ayrı algoritma arasında hız farkı olarak okumayın; küçük farklar
  gürültü sınırında.

### Ayrı panel: etkin yapılandırma

Öncelik ve restart politikasından sonra snapshot'ta saklanan üç sabit
tamsayı, aynı nesne üzerinde normal cf_get_int çağrısıyla kıyaslandı.
Aynı ikili, 11 tur, yol başına 330.000 sorgu/tur; değerler eşleşti.

| Okuma | Normal | Türlenmiş |
|---|---:|---:|
| Snapshot bir kez alınır | 17,33 ns | 1,69 ns |
| Her sorguda snapshot alınır ve bırakılır | 26,16 ns | 10,68 ns |

Bu yalnızca **sabit yuvalı sorgu** maliyetidir. Parse veya yenileme hızı
değil. Yenileme doğruluğu [ayrı C testinde](https://github.com/develooper1994/configforge/blob/e87b5f03b37e99d6fc01eda3be13d090a2ead8b1/evidence/2.2.0/json-reading-modes-publish/README.md)
dört okuyucu ve 180 yayınla; reddedilen yükleme, onay ve geri dönüş dahil
doğrulandı. Ham codec modları öncelik ve politika uygulamadığından,
bu panel ham JSON tablosuna karıştırılmadı.

## Yöntem ve sınırlar

- AMD EPYC 9V74, Linux x86-64, GCC 14.2.0, statik Release. Aynı C89
  grameri ve tüm belgenin doğrulanması. ARM, Windows veya fiziksel
  disk için genelleme yok. Ham metin geri çağrısı yalnız doğrulanmış
  ve sahibi olunan aralığı kullanır.
- 166 bağımsız ve üretilmiş örnek, yedi modda **1.162 birebir doğruluk
  çalıştırması**; Release ve ASan/UBSan altında ayrı ayrı geçti.
  Bozuk girdilerde hata kodu, gerekçe, satır, sütun, konum ve mesaj
  eşleşti. LeakSanitizer kapalıydı.
- Altı iş yükü × iki seed × yedi ölçüm. 588 mod ölçümü ve 84 A/A
  seçici kontrol, toplam **672 ham deneme**. Sıra karıştırıldı,
  ilk tur hariç. Süreçler yeni, işletim sistemi önbelleği soğuk
  sayılmadı. A/A CPU farkı medyanı %3,55–18,33. Küçük farklar
  üstünlük sayılmadı.
- [Ham ölçümler](trials), [CPU/RSS özeti](results.txt), [etkin
  yapılandırma ham sorgu kayıtları](effective.csv). Ham kayıtlar
  süreç tepe RSS'si, duvar süresi, CPU aşamaları, aralık isteği
  sayısı ve tutulan yük baytlarını içerir. Tutulan yük ayırıcı
  metadata'sı veya dosya önbelleği değildir. Bu ortak ikilide
  mod başına binary boyutu ayrıştırılmadı.

## Tekrar çalıştırma

Bu commit'in izole kopyasında, Linux:

```sh
p=evidence/2.2.0/json-modes-comparison
git apply "$p/replay-pilot.patch"
cmake -S . -B build-json-lab -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=OFF -DCF_BUILD_JSON_MODE_PILOT=ON
cmake --build build-json-lab --target configforge_serialize
cc -std=c89 -pedantic -Wall -Wextra -Werror -DCF_INTERNAL_API=1 -O3 \
  -I. -Ibuild-json-lab/staged/include "$p/modes.c" \
  build-json-lab/libconfigforge_serialize.a -lm -o modes
cc -O2 -Wall -Wextra -Werror "$p/rss.c" -o measure-rss
python3 "$p/run.py" ./modes ./measure-rss raw.csv
```

Etkin yapılandırma panelinde, yukarıda bağlı ayrı commit'teki
live-pilot.patch ve CF_HYBRID_LIVE_PILOT ile libconfigforge.a derlenir.
effective.c bu statik kütüphaneye C89, -O3, -pthread, -lm ile bağlanır
ve şu içeriği taşıyan JSON dosyasının yolu verilir:
`{"server":{"port":7103,"workers":12,"timeout_ms":12000}}`.
