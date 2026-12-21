# Üretici–Tüketici Sistemi ve Kilitlenme Tespiti

Sakarya Üniversitesi – Bilgisayar Mühendisliği – İşletim Sistemleri 2026-2027 Güz Dönem Projesi

**Grup adı:** OS-Uretici-Tuketici

**GitHub deposu:** https://github.com/irfan-kulunkoglu/OS-Uretici-Tuketici

**Grup üyeleri:** Ahmet Efe Topçu (B241210009), İrfan Külünkoğlu (B241210107), İsmet Erdem Alper (B241210105)

**Ders yürütücüsü:** Doç. Dr. Abdullah Sevin

Paylaşılan sınırlı tamponlar üzerinde eşzamanlı çalışan üretici, tüketici ve dönüştürücü
iş parçacıklarından oluşan, POSIX iş parçacıkları (pthread) ile C dilinde yazılmış bir sistem.
Sistem ayrıca bir **kilitlenme (deadlock) izleme modülü** içerir. Bu modül bekleme grafiği
(wait-for graph) kurar; döngüsel beklemeyi, bloke olmuş iş parçacıklarını ve kaynak
çekişmesini tespit edip kullanıcıya raporlar ve kilitlenmeyi bir kurban seçerek çözer.

## Derleme ve çalıştırma

Gereksinimler: Linux, `gcc` (C11) ve `make`.

```sh
make                     # bin/uretici_tuketici oluşturulur
make calistir            # ödevdeki örnek yapılandırma (configs/ornek.txt)
make deneyler            # 5 deney, her biri 60 sn -> sonuclar/
make deneyler SURE=10    # hızlı deneme: her deney 10 sn
make kilitlenme-ornegi   # tampon kilitlenmesi gösterimi
make clean
```

Doğrudan çalıştırma:

```sh
./bin/uretici_tuketici <yapılandırma> [-v 0..3] [-l gunluk.log] [-c sonuc.csv]
                                      [-t saniye] [-m tarama_ms] [-g grafik.dot]
```

| Seçenek | Anlamı |
|---|---|
| `-v N` | Ekran ayrıntı düzeyi. 0: özet, 1: + kilitlenmeler ve 5 sn'de bir durum (varsayılan), 2: + üretim/tüketim, 3: + kilit al/bırak/bekle |
| `-l D` | Günlük dosyası. Düzeyden bağımsız olarak **tüm** olaylar buraya yazılır (varsayılan `gunluk.log`, `-` kapatır) |
| `-c D` | Sonuç metriklerini CSV dosyasına bir satır olarak ekler |
| `-t N` | Çalışma süresini N saniye yapar (dosyadaki `t:` değerini ezer) |
| `-m N` | Kilitlenme izleyicisinin tarama aralığı, ms (varsayılan 50) |
| `-g D` | İlk kilitlenmenin bekleme grafiğini Graphviz biçiminde yazar (`dot -Tpng D -o g.png`) |

Ctrl+C ile program erken ve düzgün biçimde sonlandırılır; sonuç raporu yine yazılır.

## Yapılandırma dosyası

Ödevdeki biçim birebir desteklenir. `//` ve `#` sonrası yorum sayılır, satır sırası önemli değildir.

```text
A[22]      // A tamponunun kapasitesi
B[12]
t:20       // çalışma süresi (sn)
P1>A       // P1 üreticisi A'ya üretir
A>C1       // C1 tüketicisi A'dan tüketir
B>C3>A     // C3: B'den alır, işler, A'ya ekler (dönüştürücü)
P1:2       // P1 her 2 ms'de bir üretir
C1:2       // C1 her öğeyi 2 ms işler
```

Kilitlenme deneyi için eklenen iki genişletme:

* `A&B>C1`: C1 her seferinde A'dan **ve** B'den birer öğe alır. Kilitleri **yazıldığı sırayla**
  alır. `A&B` ile `B&A` yazan iki iş parçacığı kilitleri zıt sırada alır ve döngüsel beklemeye düşebilir.
* `bekletme:2`: çoklu girdili tüketici ilk kilidi aldıktan sonra kritik bölgede 2 ms çalışır.
  Bu, kilitlenme penceresini genişletir.

Ayrıştırıcı hatalı satırları dosya adı ve satır numarasıyla bildirir. Ayrıca en az 3 iş
parçacığı olup olmadığını, tanımsız tampon kullanımını ve hiç üreticisi ya da tüketicisi
olmayan tamponları denetler.

## Deneyler

| Dosya | Deney | Beklenen gözlem |
|---|---|---|
| `configs/deney1.txt` | Düşük yük: 2P/2T, 10 ms, A[6] | Düşük bloke süresi, kilitlenme yok |
| `configs/deney2.txt` | Yüksek yük: 10P/10T, 10 ms, A[20] | Yüksek verim, artan kilit çekişmesi |
| `configs/deney3.txt` | Kilitlenme: 4P/5T, A[5], B[5] | Zıt sırada kilit alan tüketiciler: sık kilitlenme, tespit ve çözüm |
| `configs/deney4.txt` | Darboğaz: 4P (50 ms) / 10T (10 ms), A[5] | Tüketiciler zamanın çoğunu boş tampon beklerken geçirir |
| `configs/deney5.txt` | Döngüsel bağımlılık: A→B→A veri hattı | Döngüsel veri akışı vardır ama C9/C10 çıkışı sayesinde kilitlenme oluşmaz |
| `configs/ek_tampon_dongusu.txt` | Ek gösterim | Çıkışı olmayan A→B→A döngüsü: dolu tamponlar üzerinden kilitlenme |

`make deneyler` her deney için şunları üretir:
`sonuclar/deneyN_terminal.txt` (terminal çıktısı), `sonuclar/deneyN.log` (tüm olaylar),
`sonuclar/deneyN.dot` (kilitlenme olduysa bekleme grafiği) ve tüm deneylerin metriklerini
içeren `sonuclar/ozet.csv`.

## Ölçülen metrikler

* **Verim:** saniyede tüketilen öğe ve sistemden çıkan öğe sayısı
* **Ortalama bekleme süreleri:** öğenin tamponda bekleme süresi, uçtan uca gecikme ve çekişmeli kilit bekleme süresi
* **CPU kullanımı:** süreç işlemci süresinin duvar saatine oranı (`getrusage`)
* **İş parçacığı bloke süreleri:** iş parçacığı başına kilit, dolu tampon ve boş tampon bekleme süreleri
* **Kilitlenme sıklığı:** dakika başına tespit edilen kilitlenme sayısı ve ortalama tespit gecikmesi

Program sonunda her tampon için bir **senkronizasyon doğruluk kontrolü** yapılır:
`eklenen = çıkarılan + kalan` ve değer toplamları için `giren = çıkan + kalan`.
Bir yarış durumu öğe kaybettirir ya da çoğaltırsa bu eşitlikler bozulur.

## Kaynak kod yapısı

```text
src/
├── main.c          giriş noktası, argümanlar, iş parçacıklarının başlatılması ve durdurulması
├── config.c/.h     yapılandırma dosyası ayrıştırıcısı (üç geçişli)
├── core.c/.h       ortak veri yapıları (öğe, tampon, iş parçacığı, sistem) ve kayıt defteri
├── buffer.c/.h     sınırlı dairesel tampon: ekleme, çıkarma, dolu/boş kontrolleri
├── sync.c/.h       izlenen senkronizasyon katmanı (mutex + koşul değişkeni + kayıt + günlük)
├── producer.c/.h   üretici iş parçacığı
├── consumer.c/.h   tüketici, dönüştürücü ve çoklu tüketici iş parçacığı
├── deadlock.c/.h   kilitlenme izleyicisi: bekleme grafiği, analiz, rapor, kurtarma
├── metrics.c/.h    performans metrikleri, sonuç raporu, doğruluk kontrolü, CSV
├── logger.c/.h     iş parçacığı güvenli günlük modülü
└── common/
    └── utils.c/.h  zaman, uyku, rastgele sayı, metin yardımcıları
configs/            örnek ve deney yapılandırmaları
docs/REPORT.pdf     teknik rapor
```

## Tasarımın ana fikirleri

1. **Senkronizasyon:** Her tamponun bir `pthread_mutex_t` kilidi ve iki koşul değişkeni
   (`dolu_degil`, `bos_degil`) vardır (monitor deseni). Beklemeler zaman aşımlıdır
   (`pthread_mutex_timedlock`, `pthread_cond_timedwait`). Böylece kilitlenmiş bir iş
   parçacığı kurban seçildiğinde beklemesinden çıkabilir.
2. **Kayıt defteri:** pthread, bir mutex'i kimin tuttuğunu dışarıya vermez. Bu yüzden her
   kilit işlemi, tek bir `kayit_kilidi` altında "kim neyi tutuyor ve neyi bekliyor"
   bilgisini kaydeder. İzleyici bu kayıttan tutarlı bir anlık görüntü alır.
3. **İlerleyebilirlik analizi:** Bekleme grafiğinde mutex beklemeleri tek uyandırıcılı
   (AND modeli), tampon beklemeleri ise çok uyandırıcılıdır (OR modeli). Yalnızca döngü
   aramak OR modelinde yanlış alarm verir. Bu yüzden önce sabit nokta yöntemiyle
   "hiçbir şekilde uyanamayacak" iş parçacıkları bulunur, ardından bunlar arasında döngü aranır.
4. **Doğrulama:** Aynı takılı küme art arda iki taramada görülmeli ve kümedeki hiçbir iş
   parçacığının ilerleme sayacı değişmemiş olmalıdır. Kurban bayrağı da aynı kilit altında,
   bu koşul yeniden doğrulanarak kurulur.
5. **Kurtarma ve yaşlandırma:** Kurban önce kilit tutanlar, sonra elinde öğe olanlar arasından,
   en az maliyetli olan olarak seçilir. Maliyet, ilerleme artı 8 × daha önce kurban seçilme
   sayısıdır. Bu yaşlandırma, aynı iş parçacığının sürekli kurban seçilip açlığa düşmesini önler.

## Not

Kod POSIX için yazılmıştır ve Linux'ta derlenip çalıştırılmalıdır. Windows'ta MinGW-w64
(winpthreads) ile de derlenebilir. Ancak Windows'ta zamanlayıcı çözünürlüğü yaklaşık 15 ms
olduğundan 2–10 ms'lik aralıklar uzar. Bu nedenle rapordaki ölçümler Linux'ta alınmalıdır.

## Deney Sonuçlarının Kısa Özeti

Aşağıdaki özet `sonuclar/ozet.csv` dosyasındaki 60 saniyelik Linux ölçümlerinden alınmıştır:

| Deney | Süre (sn) | Verim (öğe/sn) | Ort. Kilit Bekleme (ms) | Çekişme (%) | Bloke (%) | CPU (%) | Kilitlenme | Ort. Tespit (ms) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `deney1` (Düşük yük) | 60.06 | 194.71 | 0.760 | 8.43 | 0.64 | 1.81 | 0 | – |
| `deney2` (Yüksek yük) | 60.05 | 955.74 | 0.968 | 28.85 | 2.68 | 9.41 | 0 | – |
| `deney3` (Kilitlenme) | 60.08 | 10.24 | 242.026 | 99.75 | 97.01 | 2.45 | 595 | 93.1 |
| `deney4` (Darboğaz) | 60.05 | 79.48 | 0.749 | 2.48 | 65.59 | 2.49 | 0 | – |
| `deney5` (Döngüsel bağımlılık) | 60.12 | 140.12 | 0.441 | 1.36 | 71.19 | 2.68 | 0 | – |

Kısa değerlendirme:
* **Düşük vs. yüksek yük (`deney1`–`deney2`):** İş parçacığı sayısı 4'ten 20'ye çıktığında tüketim verimi yaklaşık 4.9 kat artarken (194.71 → 955.74 öğe/sn) kilit çekişmesi %8.43'ten %28.85'e, CPU kullanımı ise %1.81'den %9.41'e yükselmiştir.
* **Kilitlenme senaryosu (`deney3`):** Zıt sırada kilit alan tüketiciler nedeniyle 60 saniyede 595 kilitlenme oluşmuş, izleyici bunları ortalama 93.1 ms içinde tespit edip çözmüştür. Bu çekişme (%99.75) verimi 10.24 öğe/sn seviyesine düşürmüştür.
* **Darboğaz ve döngüsel hat (`deney4`–`deney5`):** Üreticilerin tüketicilere göre yavaş kaldığı durumlarda iş parçacıkları zamanın büyük kısmını boş tampon bekleyerek geçirmiş (%65.59 ve %71.19 bloke), ancak `deney5`'te çıkış tüketicileri sayesinde kilitlenme oluşmamıştır (`deney5` için sistemden çıkış verimi 19.91 öğe/sn'dir).
* Tüm deneylerde düşürülen öğe sayısı `0`'dır (`dusurulen = 0`).

## Gelecekteki Geliştirmeler

Mevcut sistem üretici-tüketici problemini, senkronizasyon mekanizmalarını ve kilitlenme tespitini başarıyla gerçekleştirmektedir. Bununla birlikte sistemin performansını ve güvenilirliğini daha da artırmak amacıyla aşağıdaki geliştirmeler değerlendirilebilir.

### 1. Kilitlenmenin Önlenmesi

Mevcut sistemde kilitlenmeler çalışma sırasında tespit edilmekte ve kurban seçimi yöntemiyle çözülmektedir. Gelecekte, çoklu tüketicilerin tampon kilitlerini her zaman aynı sırada (örneğin alfabetik tampon adına göre) alması sağlanabilir. Böylece döngüsel bekleme koşulunun oluşması engellenerek kilitlenmelerin meydana gelmeden önlenmesi mümkün olabilir.

### 2. Günlükleme Performansının İyileştirilmesi

Mevcut sistemde günlük kayıtları eşzamanlı olarak oluşturulmaktadır. Günlükleme işlemlerinin performansa etkisini azaltmak için kayıtların öncelikle kilitsiz veya uygun senkronizasyonla korunan bir kuyruğa aktarılması, ayrı bir iş parçacığının bu kayıtları dosyaya yazması sağlanabilir. Bu yaklaşım kritik bölgelerde geçirilen süreyi azaltabilir.

### 3. Daha Geniş Deney Ortamları

Performans ölçümleri farklı işlemci, bellek ve işletim sistemi yapılandırmalarında tekrarlanabilir. Ayrıca her deneyin birden fazla kez çalıştırılmasıyla ortalama değerler elde edilerek sistemin farklı donanım koşullarındaki davranışı daha kapsamlı değerlendirilebilir.

### 4. Performans ve Kaynak Kullanımı Optimizasyonu

İş parçacığı sayısı, tampon kapasitesi ve senkronizasyon aralıkları farklı senaryolarda karşılaştırılabilir. Elde edilen metrikler kullanılarak sistemin darboğazları belirlenebilir ve kaynakların daha verimli kullanılması sağlanabilir.

Bu öneriler mevcut sistemin temel çalışma mantığını değiştirmeden değerlendirilebilecek geliştirme alanlarıdır. Özellikle kilitlenmenin önlenmesi ve günlükleme maliyetinin azaltılması, sistemin gelecekteki performans iyileştirmeleri açısından öncelikli konular olarak değerlendirilmektedir.