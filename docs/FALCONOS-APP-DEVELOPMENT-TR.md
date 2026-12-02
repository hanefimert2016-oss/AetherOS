# FalconOS uygulama geliştirme yönergesi — FAPP/1 ve Codedium

## Uygulama türü ve sınırlar
FalconOS FAPP/1, izin listeli komutlardan ve bildirimsel GUI yorumlarından oluşur. Windows PE, Linux ELF, genel amaçlı JavaScript veya Python uygulaması değildir. Paket en fazla 4095 bayt, ASCII metin, LF satır sonları; normal komut satırları en fazla 180 karakter. Yönetici erişimi veya genel süreç çalıştırma yetkisi vermez. Sürüm semantik biçimdedir (1.0.0, 1.1.0-beta.1 gibi; çekirdek ve Marketplace doğrulamasına tabidir).

## Başlangıç örneği
Codedium Studio içinde aşağıdaki kaynak kodu yaz:

```text
# app-id: system-dashboard
# app-name: System Dashboard
# app-version: 1.0.0
# app-summary: Read-only system information
#ui:title=System Dashboard
#ui:text=Choose an action to inspect FalconOS
#ui:button=System info|uname
#ui:button=Memory|free
#ui:button=Storage|df
#ui:button=Clock|date

echo System Dashboard ready
```

id: küçük ASCII harf ile başlar, 2-32 karakter, harf/rakam/tire. Ad 2-40, özet 2-75 karakter; geçerli ASCII etiketleri kullan. Dört metadata satırı zorunlu ve benzersizdir. Kodun güvenli olmasını sağlamak için #ui:button komutları da aynı izin listesine uymalıdır.

## Düzenleme ve paket
- F5 kaydet: Desktop/project.fsh; güvenli FalconFS bağlıysa diske de kaydet.
- F6 çalıştır: izinli normal satırları denetle, sonra Terminal'de yürüt.
- F7 dışa aktar: Desktop/code.app.pkg; paket manifesti ve kaynak birlikte yazılır.
- Files içinde paketi aç, doğrulama/kurulum adımlarını izle; kurulum kısayolunun görünmesini kontrol et.
- Ctrl+S kaydet, Ctrl+Z/Y geri al/yinele.

GUI yorumları: #ui:title=..., #ui:text=..., #ui:button=Etiket|komut. Bilinmeyen GUI direktifleri reddedilir. Buton komutu yalnızca gerçek tıklama veya Enter ile yürütülür. echo metin yazdırır; date, uname, uptime, whoami, pwd, ls, help, cal, hwinfo, free, df, clear gibi tanı komutları kullanılabilir. update yalnızca durum bilgisi için (update veya update status). Sistem aracı komutları çekirdek izin listesine tabidir. Shell pipe, redirect, substitution, değişken atama ve keyfi komut çalıştırma desteklenmez.

## Doğrudan cihazdan Marketplace başvurusu (Build60, test edilmesi gereken yeni özellik)
Codedium F10 → Review. Gönderim herkese açık GitHub issue olarak oluşturulur; paket kaynak kodu kamuya açık olacaktır. Yalnızca kendi erişim yetkine sahip olduğun FalconOS-Marketplace deposu için, kısa süreli fine-grained GitHub erişim anahtarı oluştur. Repository permissions: Issues read/write; Contents write, Actions write veya geniş hesap erişimi verme. Anahtar github_pat_ ile başlamalıdır. FalconOS ekranında maskeli olarak girilir; Enter açıkça gönderir; Esc iptal eder. Anahtar paket, disk, log veya issue içeriğine yazılmaz ve gönderim/iptal/odak kaybı sonrasında bellekten silinir. GitHub parola veya anahtarını sohbet mesajına yapıştırma.

İstek doğrulanmış TLS üzerinden sabit api.github.com endpoint'ine POST edilir; redirect izlenmez ve yalnızca eksiksiz HTTP 201 cevabı başarı sayılır. Başarı "Review created on GitHub; awaiting approval" mesajıdır. Bu aşamada uygulama mağazada yayımlanmış değildir. GitHub hesabının/anahtarının hedef depoya Issues yazma izni gerekir.

## İnceleme ve gerçek yayın
Maintainer, GitHub'daki issue numarasıyla Linux/Windows uyumlu Python ve gh CLI ortamında:

```bash
python3 tools/import_app_submission.py --issue 123 --output review
```

Araç base64 paketi çıkarır, SHA-256 ve FAPP manifest/komut kurallarını yeniden kontrol eder. İncelemeyi bitirdikten sonra açıkça `--submit` kullanarak mevcut submit_app_review.py akışı üzerinden PR aç. PR'ın onaylanıp Marketplace main'e alınması ve gerçek katalog CI'sının geçmesi gerekir. İmza ve katalog SHA doğrulamalarını atlama. Yeni katalog oluştuğunda Discover F5 yenile, uygulamayı indir, kur ve çalıştır. Issue/PR tek başına mağaza yayını değildir.

## Sürüm yayın checklist
1. Kaynak ve manifest doğrulandı; örnek cihazda çalışıyor.
2. Paket sınırları ve izin listesi geçti.
3. Sürüm artırıldı, eski sürümle karıştırılmadı.
4. Review issue ve PR gerçekten oluşturuldu.
5. Maintainer onayı ve Marketplace CI tamamlandı.
6. Katalog hash değeri indirilen paketle eşleşiyor.
7. Discover kurulum ve çalıştırma doğrulandı.

## Gelecek SDK
FAPP/2 için ayrı süreç, bağımsız bellek, sistem çağrıları, GUI widget API, imzalı paket, kaynaklar ve daha büyük paket deposu tasarlanmalıdır. Bu özellikler mevcut FAPP/1 ile karıştırılmamalıdır.
