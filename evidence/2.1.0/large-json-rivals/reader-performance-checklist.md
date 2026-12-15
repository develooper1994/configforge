# Yeni veri biçimi için performans kontrol listesi

Amaç: Eski biçimlerden öğrenilenleri yeni okuyucuya baştan taşımak, ama bir iş yükündeki kazanımı başka bir iş yüküne ölçmeden mal etmemek.

## İlk tasarım ve uygulama

- [ ] **Önce sözleşme.** Tipler, sayısal kesinlik, UTF-8/kaçış, yinelenen anahtarlar, hata sırası ve konumu, bellek/derinlik sınırı ve akışın çıktı sırası belli olsun. Eski yolu referans tut veya sade, taşınabilir bir yol oluştur.
- [ ] **İkinci geçişin nedenini sor.** Doğrulanmış düz metni ikinci kez ayrıştırma; mümkünse tüketiciye dilim olarak ver, sahiplik ya da ömür gerektiriyorsa bir kez kopyala. Kaçış, normalizasyon, hata kontrolü ve ödünç alınan tamponun ömrü korunmalı. XML gibi ileri bilgiye ihtiyaç duyan akışlarda ikinci geçişi körlemesine birleştirme.
- [ ] **Tarama ve dönüşümü birlikte düşün.** Uygun sayı veya sabit ikili alanda doğrulama, biriktirme ve taşmayı aynı geçişte dene. Hızlı yol yalnız gerçekten kapsadığı grubu alır; uzun sayı/ondalık/üs gerektiğinde aynı imleçten kesin geri dönüş. Yuvarlama varsayılan değil, ayrı sözleşme. Sabit tampon boyutu veri türünün aralığı değildir.
- [ ] **Gerekeni, bir kez, sınırlı bellekle üret.** Kopyalanan baytları, ayırma sayısını ve en büyük çalışma alanını say. İlk seçenek yeniden kullanılabilir tampon veya parçalar; karmaşık ayırıcı ancak ölçüm işaret ederse. Birikimli tahsis baytı tepe RAM değildir.
- [ ] **Taşınabilir taban, ardından seçilen hız yolları.** Uygunsa derleme hedefi kullan; değişmeyen CPU/OS yeteneklerini bir kez belirle; boyut ve içerik eşiğini sıcak döngüden önce değerlendir. SWAR/SIMD ancak eşdeğer çıktı ve tekrar eden fayda varsa; 32/64 bit ve endian farklılıklarında güvenli tabanı koru.

## Bir yöntem başka biçime taşınmadan

| Ders | Nerede dene? | Neyi otomatik varsayma? |
|---|---|---|
| [JSON’da ikinci metin taramasını kaldırmak](string-path/README.md) | Düz metin ağırlıklı TOML, YAML, INI ve Properties | “Düz” yolun kapsamı aynı değil; devam satırı, kaçış ve normalizasyon biçime ait. |
| [TOML’de tek geçişte rakam doğrulama](first-warm-radix/README.md) | Diğer sayısal metin okuyucuları ve sabit düzenli alanlar | JSON’da farklı tabanlar yasal değildir; işaret, taşma ve hata önceliği değişmez. |
| [XML’de aşamaları ve ek kopyayı ayrı ölçmek](xml-sink-copy-profile/README.md) | Akışlı çıktı ile tam belge çıktısı arasında seçim yapan her okuyucu | XML’de kardeş bilgisi gerekebilir; az kopya tek başına rakip farkını açıklamaz. |
| [XML’de ad indeksi denemesi](xml-index-probe/README.md) | Benzer veri şekline yeni hipotez gerektiğinde | Kazanç tekrarlanmadı; aynı fikri kanıt olmadan tekrar ekleme. |

## Birleştirme ölçütü

- [ ] Aynı girdi, doğrulama kapsamı ve çıktı ile karşılaştır. Akış→akış, tam ağaç→tam ağaç; yalnız tarama ile tam ayrıştırmayı ayrı satırlara yaz. Rakibin dili filtre olmasın.
- [ ] Geçerli ve geçersiz örneklerde değeri, tipi, sırayı ve gerekli hata ayrıntılarını birebir doğrula. Gerçek örnek + açık tohumlu değişen girdiler kullan; benchmark için özel ürün yolu ekleme.
- [ ] Küçük/çok sayıda ve büyük belgeyi ayrı ölç. İlk çağrıyı ısınmış tekrardan ayır, sıra değiştir. CPU/duvar süresi, tepe RAM, tahsis ve bağlanan binary boyutunu sakla. Aynı hedefi, derleyiciyi, bayrakları ve arşiv sırasını kullan.
- [ ] Kazancı, kaybı ve ölçülmemiş hedefi yaz. Önceki doğrulanmış kazanımların altına düşme; donanım/biçim sınırlarını ve elenen fikirleri yeni sürüm notuna geçir.
