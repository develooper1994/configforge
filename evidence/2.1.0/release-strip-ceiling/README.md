# Release strip sınırı ve alternatifler

15 Aralık 2026. Exact taban `47b69a50d1d529dbc9ee06028f6aab4671908c43`; Debian 13 x86-64, GCC 14.2 Release, GNU Binutils 2.44. Beş ConfigForge CLI aracı. Bu Linux glibc deneyidir: musl, Darwin ve Windows dağıtım kanıtı değildir. PR #264 aynı kapsamda yalnız native strip + son dosya smoke önerir; seçenekleri zorlamak release varsayılanına eklenmedi.

| GNU strip, aynı beş ELF | Disk baytı toplamı |
|---|---:|
| İşlem yok | 1.984.248 |
| Sadece debug | 1.976.928 |
| Unneeded / all (aynı çıktı boyutu) | 1.842.864 |
| All, ayrıca .comment kaldır | 1.842.344 |
| ELF bölüm başlıklarını da kaldır | 1.832.144 |

Her varyantta 7 komutun stdout/stderr/çıkış kodu eşleşti (6 × 7 gözlem). PT_LOAD dosya ve bellek boyutları değişmedi. Başlıksız ELF, bu makinede çalıştı ama readelf bölüm listesini yitirdi. Yalnızca 10.720 bayt ek tasarruf: platform/destek riskine değmez. Build ID'yi, dinamik yükleme/sürümleme bilgilerini, unwind veya güvenlik notlarını seçerek sökmedik. Statik/LTO SDK arşivlerine dokunmadık.

## Alternatifler

- **Bağlayıcı bölüm elemesi.** Temiz exact kaynak, `-ffunction-sections -fdata-sections` + `-Wl,--gc-sections`; ardından aynı `--strip-all`. 1.842.864 → 1.333.672 bayt (−%27,6). Önceki ile 7/7 çıktı ve çıkış kodu birebir eşleşti. Bu küçük smoke örneğidir, tam özellik/ABI/target kabulü veya hız sonucu değildir. [GNU ld](https://sourceware.org/binutils/docs/ld.html).
- **Arşiv sıkıştırması.** Aynı 3.850.240 B tar: gzip varsayılan 1.526.168 B, gzip -9 1.516.122 B, xz -6 572.924 B, zstd -19 615.500 B. Dördü açılınca orijinal tar ile byte eşit. Sıkıştırma aktarımı küçültür, çalıştırılan dosyayı değil. Bu tek Linux paketidir; mevcut tar.gz sözleşmesini otomatik değiştirmiyoruz.
- **Ayrı debug dosyası.** RelWithDebInfo front aracında `objcopy --only-keep-debug`, sonra `strip --strip-all`, sonra `objcopy --add-gnu-debuglink`; çalıştırma çıktısı ve GNU build ID korundu, companion `.debug_info` içerdi. Program 14.488 B, ayrı debug dosyası 23.648 B. Bu prototip yalnız front için; dağıtımda debug dosyası doğru build ID ile ayrı tutulabilir. [GNU binutils yöntemi](https://www.sourceware.org/binutils/docs/binutils/objcopy.html).

**Release kararı:** Native strip + paketlenmiş kopyanın testi. Section başlıklarını sökme. Bağlayıcı elemesini ayrı adayda format, export/ABI ve platform matrisi ile doğrula. Aktarım sıkıştırmasını ayrı ve geri uyumlu ele al. Hiçbiri bu deneyle main veya release'e geçirilmedi.

[Varyant sürücüsü](strip-ceiling.py) · [normal derleme](stock.json) · [GC derlemesi](gc.json). Sürücü derleme klasöründeki beş aracı ayrı scratch dizinine kopyalar ve sabit, zararsız JSON örnekleriyle kontrol eder.
