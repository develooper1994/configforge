# ConfigForge bağımsız serialization paketi

**Karar:** Aynı depo, aynı C kaynakları, ayrı kurulabilir SDK. 2.1.0 kapsamına girmez. Mevcut tam ConfigForge paketi ve sonrası için tek CLI / tek süreç / tek çalıştırılabilir dosya hedefi korunur. Ayrı depo, bağımsız sürüm numarası, registry yayını ve yeni biçim bu planın parçası değil.

**Paketleme varsayılanı: statik.** Paylaşımlı SDK yalnız `--shared` (CMake karşılığı `BUILD_SHARED_LIBS=ON`) ile seçilir. Statik, serializer kütüphanesinin uygulamaya arşivden bağlanması demek; sistem kütüphaneleri dahil tamamen statik bir çalıştırılabilir dosya garantisi değil. Tam ConfigForge paketinin varsayılanları bu prototiple değişmez.

## Plan

| Aşama | İş | Bitiş koşulu |
| --- | --- | --- |
| 0. Sınırı kanıtla | Kurulmuş paketi dış C89 tüketiciyle dene; tam kütüphane olmadan ayrı paket prototipini yer değiştirerek doğrula. | Linux statik ve paylaşımlı kurulum kanıtı aşağıda. |
| 1. Kurulum sözleşmesi | Kütüphane, gerekli başlıklar, üretilmiş seçenek başlığı, lisans/SBOM, CMake ve pkg-config; sürüm/ABI tam paketle uyumlu. Mevcut tam hedef adı korunur. | Dış tüketici tam ConfigForge arşivi, CLI veya çözümleyici başlığı olmadan derlenir. Statik isteğe bağlı bağımlılıklar kurulum makinesinde bulunur; üretici makineye sabit mutlak yol yok. İki kopya aynı son dosyaya bağlanmaz. |
| 2. CI ve hedef profilleri | Linux x86-64 ve ARM64, Windows ve macOS; statik/paylaşımlı, dar ve varsayılan biçim setleri, en az bir real-off profil. | Her paketi temiz makinede/runner’da kur, taşı, dış tüketiciyi çalıştır. UTF-8, sayısal tip, decode/encode ve açık ABI profili; izin verilen C API, kütüphane bağımlılıkları ve paket boyutu manifestte. |
| 3. Boyut ve CLI | Kurulan SDK baytı ile aynı işlevleri içeren bağlı son dosyayı ayrı ölç. Tek CLI birleşimini ayrı değişiklikte yap. | Sadece gerekli biçimleri açan profil ve hedef bazlı boyut/performans sonuçları; ikinci CLI zorunluluğu veya alt süreç yok. |

## İlk kanıt: 15 Aralık 2026

Taban: `47b69a50d1d529dbc9ee06028f6aab4671908c43`, GCC 14.2, CMake MinSizeRel, Linux x86-64. Ürün kaynakları veya aktif yayın dalı değiştirilmedi. [Bileşen prototipi](component.cmake) geçici kopyadaki kurulum betiğine eklenir. Prototipin yeni paketi `ConfigForgeSerialize::configforge_serialize` hedefini verir.

- Mevcut tam paket, yalnız serialization hedefine bağlanan dış C89 JSON tüketicisini zaten çalıştırıyor. Ancak tam arşivi kaldırınca mevcut ortak CMake export, `libconfigforge.a` eksik diye daha yapılandırmada duruyor.
- XML açık statik prototip, yalnız `serialization` kurulum bileşenini ayrı bir dizine kurdu. Dizin taşındıktan sonra dış C89 JSON tüketicisi hem CMake hem `pkg-config --static` ile derlenip çalıştı. Ana arşiv, resolver üst başlığı ve eski tam CMake paketi yoktu.
- XML ve real kapalı paylaşımlı prototipte sadece `configforge_serialize` hedefi derlendi. Taşınan kurulumdan dış C89 tüketici çalıştı, dinamik bağımlılık `libconfigforge_serialize.so.2` idi; `libconfigforge` yoktu. Üretilen başlık iki seçeneği de kapalı taşıdı.
- Tam kurulum bileşen açıkken de aynı kaldı; yalnız zaman damgalı mevcut SBOM alanı yeniden üretildi. Örnek statik paket (taşınan SDK) 456.350 bayt, tam kurulum 1.514.472 bayt. Bunlar kurulum ağacı ölçümleri; tek CLI’nin küçüldüğü anlamına gelmez.
- **Açık:** Statik XML açık CMake export hâlâ bu üretici sistemindeki Expat yolunu mutlak taşıyor. Aynı makinede dizin taşıma geçti; farklı makineye taşınabilirlik kanıtlanmadı. Üretim adımı `find_dependency`/yeniden çözülen hedefler, SDK’ya özel SBOM, platform matrisi ve dış tüketicide yazma testi eklemeli.

## Statik prototipi yeniden çalıştır

Tam boş bir geçici dizine exact tabanı klonlayıp, işaret edilen iki dosyayı bu araştırma kaydından kopyala. Kendi çalışma dalına değil, geçici kopyaya uygula:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_SHARED_LIBS=OFF \
  -DCF_WITH_XML=ON -DCF_BUILD_TESTING=OFF -DCF_BUILD_TOOLS=OFF -DCF_BUILD_EXAMPLES=OFF
cmake --build build --target configforge configforge_serialize
cmake --install build --prefix "$PWD/full"
cat /path/to/component.cmake >> cmake/ConfigForgeInstall.cmake
cmake -S . -B build -DCF_EXPERIMENT_SERIALIZE_COMPONENT=ON
bash /path/to/smoke.sh
```

## Statik varsayılan / shared isteğe bağlı

Her iki yolu da Linux’ta [aynı kurulum sürücüsüyle](build-component.sh) doğruladım:

```sh
bash build-component.sh /path/to/configforge /tmp/cf-static
bash build-component.sh --shared /path/to/configforge /tmp/cf-shared
```

Betik exact tabanı geçici kaynak kopyasına alır, yalnız serialization hedefini derler; SDK’yı kurar, taşır ve C89 dış tüketicisini çalıştırır. `--xml` ayrı opt-in; üretici-makine bağımlılığına ilişkin yukarıdaki sınırlama geçerli.

- Varsayılan: SDK’da `libconfigforge_serialize.a`; tüketicide serialization `.so` bağımlılığı yok. `libc` dinamik kaldı.
- `--shared`: SDK’da `.so`; tüketicinin dinamik bağımlılığı `libconfigforge_serialize.so.2`. Aynı JSON testi geçti.
- Her iki SDK’da da ConfigForge resolver kütüphanesi yok. Bu, ConfigForge’un tek CLI planını veya 2.1.0 paketlerini değiştirmez.

- [Statik LTO açık/kapalı ilk ölçüm](lto-profile.md). Genel hız veya tüm SDK’larda zorunlu LTO kararı değil.
