# VkAtlas debugger rehberi

Bir uyarının nereden çıktığını görmek için önce [VKADebugger.cpp](src/parser/VKACustomParser/VKADebugger.cpp) içindeki `validate` fonksiyonunu oku. Bu fonksiyon, kaynakta görülen işlemleri sırayla yürütür. Her Vulkan çağrısında o ana kadar bilinen değerleri kontrol eder.

## İlk deneme

Aşağıdaki iki parçayı ayrı dosyalar olarak seç. `builders.cpp` yan dosya, `render.cpp` ana dosya olsun. Bu parçalar analiz girdisidir. Çalışan bir Vulkan uygulaması gerektirmez.

```cpp
// builders.cpp
VkFenceCreateInfo makeFenceInfo() {
    return {};
}
```

```cpp
// render.cpp
void render(VkDevice device, VkFence* out) {
    auto info = makeFenceInfo();
    vkCreateFence(device, &info, nullptr, out);
    info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    vkCreateFence(device, &info, nullptr, out);
}
```

1. **Choose primary file** ile `render.cpp` dosyasını seç. **Add context files** ile `builders.cpp` dosyasını ekle.
2. **Convert** düğmesine bas. **Debugger diagnostics** bölümünü aç. İstersen işaretli node’un üstünde bekleyerek aynı bulgunun metnini okuyabilirsin.
3. İlk çağrıda `info.sType` sıfırdır. `VkFenceCreateInfo` için bu değer yanlıştır. İkinci çağrıdan önceki atama, ilk çağrının bulgusunu değiştirmez.
4. Yan dosyayı çıkarıp tekrar denersen `auto` için bu fonksiyonun dönüşü bilinmez. Bu durumda debugger kesin bir `sType` hatası üretmez.

Bu örnek yalnızca `sType` kontrolünü gösterir. Handle sahipliğini ve önceki çağrının sonucunu yöneten uygulama kodu ayrıca gerekir.

## Bir çağrının izlediği yol

```text
vk.xml  ->  GraphContext  ->  VKASpecCache::bake  <-  validusage.json
                                      |
                                 vka_spec.bin
                                      |
ana AST  +  yan AST  ->  VKAResourceManager::collect
                                      |
                         symbols + trackedExpressions + arguments
                                      |
                          VKADebugger::validate
                                      |
                       DiagnosticIssue + ASTNode::statusMsg
                                      |
                         ImGui paneli ve node ayrıntıları
```

[VkAtlasMain.cpp](src/VkAtlasMain.cpp) açılışta XML’i okuyup `GraphContext` oluşturur. XML bilgileri lexer, parser ve editör tarafından da kullanıldığı için binary cache mevcutken bile bu adım çalışır. `loadOrBake`, derlenmiş kuralları açar veya yeniden üretir. `setSpecCache`, cache’i arayüze taşır ve ikinci bir tam kopya oluşturmaz.

[interface.cpp](src/core/interface.cpp) içinde `parseSource` dosyayı okur ve ilgili AST’ye ekler. `convertSelection` ana dosyayı ve yan dosyaları iki ayrı ağaçta toplar. Kaynaklar toplandıktan sonra `validate` çağrılır ve yalnızca ana ağaç için grafik kurulur. `drawFileSelection` içindeki `rayQuery` seçimi analiz varsayımıdır. `drawGraph` toplam bulgu sayısını, `drawDebuggerDiagnostics` ayrıntıları gösterir. Her karede kuralları tekrar çalıştırmaz.

## SDK verisi ve VUID eşleme

[VKASpecCache.hpp](src/parser/VKACustomParser/VKASpecCache.hpp) kayıt biçimlerini, [VKASpecCache.cpp](src/parser/VKACustomParser/VKASpecCache.cpp) okuma ve derleme işini içerir.

| Fonksiyon | Görevi |
|---|---|
| `registryPath` | `VULKAN_SDK/share/vulkan/registry` yolunu bulur. |
| `resolveDefaultCachePath` | Çalışma dizinindeki `vka_spec.bin` dosyasını seçer. SDK dizinine dosya yazmaz. |
| `computeSDKFingerprint` | SDK yolu, XML ve JSON dosyalarının boyutları ve değişiklik zamanlarından bir değer oluşturur. İçerik özeti hesaplamaz. |
| `loadOrBake` | Uyumlu cache’i yükler. Bu mümkün olmazsa bellekte kuralları üretir ve diske kaydetmeyi dener. |
| `resolveEnumNumeric` | Enum adından sahibini, ardından sayısal değeri bulur. Arama başarısızsa `std::nullopt` döner. |
| `bake(ctx)` | SDK’nın varsayılan JSON yolunu kullanır. |
| `bake(ctx, path)` | Verilen JSON’u açar. Struct alanlarını, bit maskelerini, pointer ve sayaç ilişkilerini, komut parametrelerini ve VUID indekslerini hazırlar. Testler geçici bir dosya da verebilir. |
| `CompiledStructRule::findMemberIndex` | Alanın 64 bit FNV-1a hash’ini küçük alan indeksine çevirir. Bulamazsa `-1` döner. |
| `compileAccessRules` | Üç synchronization2 barrier tipinin kaynak ve hedef yönleri için erişim biti, izin verilen stage maskesi, özellik koşulu ve tam VUID eşlemesini kurar. |
| `saveToBinary` | Başlık, struct ve komut kuralları, handle kimlikleri ve bağlı VUID kayıtlarını yazar. |
| `loadFromBinary` | Magic, sürüm, fingerprint, uzunluk ve indeks sınırlarını kontrol eder. Okuma tamamlanırsa geçici cache’i etkinleştirir. |

`BinaryCacheHeader.version` şu anda 2. Binary yerleşimi veya hazır kuralların anlamı değiştiğinde bu sürümü artır. Böylece eski bir dosya yeni kurallarla karışmaz. Cache, aynı uygulama ve platform için yerel bir hızlandırma dosyasıdır.

### JSON okuyucusu

[VKAValidUsage.cpp](src/parser/VKACustomParser/VKAValidUsage.cpp) içindeki sınıf SDK’nın şema 2 düzeni için yazıldı. Yeni bir harici bağımlılık eklenmedi.

| Fonksiyon | Görevi |
|---|---|
| `load` | JSON’u okur, varsa UTF-8 BOM’u atlar. Okuma başarısızsa kısmi kayıtları temizler. |
| `consume` | Boşlukları geçerek beklenen ayırıcıyı tüketir. |
| `readObject` | Şema sürümünü ve `validation → sahip → grup` yapısını okur. |
| `readGroup` | Dizideki `vuid`, `text` ve `page` alanlarını alır. Sahip adıyla uyuşmayan kimlikleri atlar. |
| `readString`, `readHex`, `appendUTF8` | JSON kaçışlarını, Unicode kodlarını ve vekil çiftlerini UTF-8 metnine dönüştürür. |
| `plainText` | HTML etiketlerini ayıklar, yaygın HTML karakter referanslarını çözer ve boşlukları düzenler. |
| `bind` | Tam kimliği arar. İlk eşleşmede kaydı `vuids` vektörüne ekler. Sonraki eşleşmeler aynı indeksi kullanır. |

JSON geçici olarak bellekte indekslenir. Cache’e yalnızca bağlanan kayıtlar girer. Bir uyarıdaki `vuidIndex`, o anda kullanılan `cache.vuids` vektörüne aittir. Başka bir SDK veya yeni bir cache için kalıcı kimlik olarak kullanma. Dışarı kaydedilecek değer, kaydın tam `vuid` metnidir.

`VUID-VkFenceCreateInfo-sType-sType` tam bir kimliktir. `sType-unique` farklı bir koşula aittir. Tam eşleşme yoksa XML’den doğrulanabilen bir hata `VKATLAS-STYPE` gibi yerel kimlikle görünür. Numaralı barrier kurallarında tam SDK kaydı yoksa ilgili kural derlenmez. Prefix araması veya numara tahmini yapılmaz. [Khronos’un VkFenceCreateInfo sayfası](https://docs.vulkan.org/refpages/latest/refpages/source/VkFenceCreateInfo.html) iki kuralı ayrı ayrı gösterir.

## Parser’ın debugger’a verdiği bilgiler

[VKALexer.cpp](src/parser/VKACustomParser/VKALexer.cpp) token’ların bitiş konumunu son karakterin bir sonrası olarak kaydeder. Böylece `&info`, `{}`, `makeFenceInfo()` gibi ifadeler kaynak metninden doğru sınırlarla alınır.

[VKAParser.cpp](src/parser/VKACustomParser/VKAParser.cpp) içinde debugger’ın kullandığı başlıca adımlar şunlardır.

| Fonksiyon | Ürettiği bilgi |
|---|---|
| `tryParseFunction` | Fonksiyon adı, basit dönüş tipi ve parametresiz olup olmadığı. Önceki bildirimin üzerinden atlayıp bir sonraki fonksiyona karışmaması için ifade sınırlarını gözetir. |
| `parseControlStatement` | Koşul içindeki Vulkan çağrıları, blok sınırları ve doğrudan dönen struct başlatıcısı. |
| `tryParseDeclaration`, `parseInitializer` | Bildirilen tip, değişken adı, başlangıç ifadesi ve varsa içindeki Vulkan çağrısı. |
| `parseStructInitializerMembers` | `.sType = ...` gibi isimli alanlar ve sıralı başlatmada XML’deki alan sırası. |
| `tryParseMemberAssignment` | `info.sType = ...` veya `p->sType = ...` gibi yazma işleminin kaynak aralığı. |
| `parseCommandCall` | Komut adı ve argüman node kimlikleri. |
| `buildGraphLayout` | Analiz bittikten sonra ana ağacın pin, bağlantı ve konum bilgileri. |

## Kaynak takibi

[VkAtlasData.h](src/common/VkAtlasData.h) içindeki `TrackedValue` bir sayı, bir `known` biti ve bir `isAddress` biti taşır. Sıfır geçerli bir değer olabilir. Örneğin `VK_STRUCTURE_TYPE_APPLICATION_INFO` sıfırdır. Çözülemeyen bir ifade için `known = false` kullanılır. Bir sembol adresi `symbolIndex + 1` ile saklanır. Bu değer analiz içindeki referanstır, gerçek CPU adresi değildir.

| Yapı | İçeriği |
|---|---|
| `SymbolEntry` | Bildirim node’u, blok, tip, değişken adı, sayısal değer veya adres, varsa struct durumunun indeksi. |
| `TrackedExpression` | Kaynak sırasındaki işlem. Struct başlatma, alan yazma, Vulkan çağrısı, handle devri veya sıfırlama olabilir. |
| `TrackedArgument` | Çağrı anında çözülen sembol indeksi ve değer. Çağrıdaki `firstArg` bu doğrusal dizinin başlangıcını gösterir. |
| `WrapperInfo` | Yan dosyadan elde edilen dönüş tipi, dönüş konumu ve tekrar uygulanacak yazmalar. |

[VKAResource.cpp](src/parser/VKACustomParser/VKAResource.cpp) kaynak kodunu bu kayıtlara dönüştürür.

| Fonksiyon | Görevi |
|---|---|
| `collect` | Önceki analizi temizler, yan dosyaları indeksler, node kimliklerini vektör konumlarına bağlar ve kaynak sırasına göre işlemleri toplar. |
| `findNode` | `idToIndex` ile node kimliğini AST içindeki konumuna çevirir. |
| `makeSymbolKey`, `findSymbol` | Blok kimliği ile isimden anahtar oluşturur. Üst node’lara yürüyerek en yakın tanımı arar. |
| `trim` | Kaynak metninin etrafındaki boşlukları ve sondaki ifade bitiricisini atar. |
| `evaluateValue` | Basit sabitleri, enum’ları, sayıları, `&x` adreslerini, bilinen değişkenleri ve bit düzeyinde OR ifadelerini çözer. OR’un bir parçası bilinmiyorsa tüm sonuç bilinmez. |
| `indexWrappers` | Yan AST’deki parametresiz fonksiyonları tarar. Doğrudan dönen aggregate veya yerel struct için yazmaları toplar. Aynı isimle birden fazla uygun tanım varsa eşlemeyi kullanmaz. |
| `findWrapper` | `factory::make()` gibi bir başlangıç ifadesini mevcut kapsamdan başlayarak arar. |
| `collectDeclaration` | Yeni sembol açar. Tanınan wrapper’ın sonucuyla `auto` tipini çözer. Yan dosyanın adreslerini ana AST’ye taşımadan alan yazmalarını ana initializer node’una bağlar. |
| `collectInitializer` | Aggregate’in belirtilmemiş alanlarının sıfırlandığını kaydeder. Sonra verilen alanların değerlerini sırayla ekler. |
| `collectAssignment` | Alanın indeksini ve sağ tarafın o andaki değerini kaydeder. Dış bloktaki değişkene koşullu bir yazma yapılırsa kesinlik kaybolur. Geri dönen nesneye kopyalanan handle’ları da izler. |
| `collectCall` | Çağrıyı işlem dizisine ekler ve argümanları o anda görülebilen sembollere bağlar. |

## VKADebugger’ı adım adım okuma

[VKADebugger.hpp](src/parser/VKACustomParser/VKADebugger.hpp) üç geçici yapı tanımlar. `ValidationContext` bir analiz boyunca AST’yi, kaynak yöneticisini ve cache’i referansla tutar. `StructState` bir struct’ın o andaki alanlarını, `HandleState` oluşturma ve yok etme çağrılarını izler. Her `validate` çalışması kendi durumunu kurar.

| Fonksiyon | Ne yapar |
|---|---|
| `validate` | Önceki debugger işaretlerini temizler, parser uyarılarını korur. İşlemleri sırayla okur. En sonda yerel olarak oluşturulup serbest bırakıldığı veya döndürüldüğü görülemeyen handle’lara uyarı verir. |
| `StructState::apply` | Başlatmada eski durumu sıfırlar. Bir üye yazıldığında yalnızca o üyenin değerini, kaynak node’unu ve iki maskeyi günceller. |
| `StructState::known` | Alanın `knownMask` içindeki bitini okur. Değer bilinmiyorsa o değere bağlı kesin hata üretilmez. |
| `StructState::source` | Üye açıkça yazıldıysa son yazmanın node’unu, aksi halde başlatma node’unu döndürür. |
| `validateCommandCall` | Komut parametrelerini XML’den hazırlanmış kurallarla eşler. Sayaç biliniyorsa dizi ilişkisini dikkate alır, zorunlu null pointer’ları raporlar, struct adreslerini izler ve handle durumunu günceller. |
| `validateStruct` | Gerçek tip ile beklenen canonical tipi karşılaştırır. Ardından `sType`, flag bitleri, zorunlu maskeler ve pointer kurallarını denetler. Tanınan iç struct adreslerini izler. `visiting` aynı zincirde döngüye girmeyi önler. |
| `validateAccess` | Erişim biti etkin mi, stage’lerden en az biri uyumlu mu ve gerekli özellik durumu biliniyor mu diye bakar. |
| `describeValue` | Kaynaktaki sağ tarafı, sıfır başlatma bilgisini veya wrapper’dan gelen sayısal değeri gösterir. |
| `reportIssue` | Bulgu kaydını ekler, kaynak ve çağrı konumunu birleştirir, node’un önem seviyesini yükseltir ve metni `statusMsg` sonuna ekler. |

### Alanların bellekteki yerleşimi

`StructState` yalnızca izlenen struct’lar için oluşturulur. `values[64]` alan başına 8 bayt, `memberNodeIds[64]` alan başına 4 bayt kullanır. İki dizinin toplamı 768 bayttır. Maskeler ve diğer alanlar buna eklenir. Her atama için bu dizilerin yeni kopyası tutulmaz. Bir yazma tek bir `TrackedExpression` olarak kaydedilir.

- `knownMask & (1ULL << i)` sıfırdan farklıysa i numaralı alanın değeri bilinir.
- `addressMask & (1ULL << i)` sıfırdan farklıysa sayı, başka bir sembolün kodlanmış adresidir.
- `value & ~validMask` tanımlı maskenin dışındaki bitleri verir.
- `stages & allowedStages` sıfırsa, erişim için kabul edilen stage’lerin hiçbiri seçilmemiştir.

Örneğin `VkFenceCreateInfo info{}` bütün alanları sıfır başlatır. `VkFenceCreateInfo info` bildirimi ise alanları bilinmeyen durumda bırakır. `info.flags = getFlags()` yalnızca `flags` alanının kesinliğini kaldırır. `sType` önceki değerini korur.

### Mesaj biçimi

`DiagnosticIssue` içinde `nodeId` işaretlenen ana node’u, `callNodeId` Vulkan çağrısını, `ruleId` yerel kuralı, `vuidIndex` varsa SDK kaydını gösterir. `UINT32_MAX` bağlı VUID bulunmadığı anlamına gelir. `severity` görsel önemi belirler. `message` başlık, `found` elde edilen değer, `expected` beklenen değer, `source` kaynak zinciridir.

```text
Error     VkFenceCreateInfo has an incorrect sType
Found     sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO
Expected  sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO
Source    test.cpp:3 -> vkCreateFence at line 4
Spec      VUID-VkFenceCreateInfo-sType-sType
```

SDK metni bunun altında görünür. Aynı node birden fazla kurala takılırsa kayıtlar ayrı kalır ve node en yüksek önemi gösterir. Yerel handle uyarılarının başında `VKATLAS-` bulunur. Bunlar incelenmesi gereken sahiplik durumlarıdır.

## Özel barrier kuralı nasıl çalışır?

`vkCmdPipelineBarrier2(cmd, &dep)` çağrısında `dep.imageMemoryBarrierCount = 1` ve `dep.pImageMemoryBarriers = &barrier` ise debugger ilgili barrier’ı takip edebilir. Aynı kurallar `VkMemoryBarrier2`, `VkBufferMemoryBarrier2` ve `VkImageMemoryBarrier2` için hem `src` hem `dst` yönünde derlenir.

| Erişim | Özellik | Uyumsuz stage için SDK son eki |
|---|---|---|
| Color attachment write | Ek koşul yok | `03911` |
| Acceleration structure read | `rayQuery` açık | `03927` |
| Acceleration structure read | `rayQuery` kapalı | `06256` |
| Acceleration structure read | `rayQuery` bilinmiyor | Bu iki kuraldan hiçbiri raporlanmaz |

`rayQuery` varsayılan olarak **Unknown** gelir. Ayarı analiz edilen cihazda etkinleştirilen özelliğe göre seç. Özelliğin donanım tarafından desteklenmesi ile uygulamanın onu etkinleştirmesi farklı bilgilerdir. Koşulların tamamı [Khronos VkImageMemoryBarrier2 sayfasında](https://docs.vulkan.org/refpages/latest/refpages/source/VkImageMemoryBarrier2.html#VUID-VkImageMemoryBarrier2-srcAccessMask-03927) bulunur.

## Yeni bir VUID eklemek için

1. Hedef SDK’daki `validusage.json` içinde struct veya komutun grubunu bul. Tam kimliği ve kuralın bütün koşullarını oku. Aynı alanın birden fazla numaralı kuralı olabilir.
2. Kuralı karar verebileceğin en küçük koşullara ayır. Hangi değerler gerekli, hangi koşullar kuralı devre dışı bırakıyor, hangi durumlarda sonuç bilinmiyor?
3. `bake` içinde alan indekslerini ve varsa bit maskelerini XML’den çöz. `usage.bind` ile tam SDK kaydını bağla. Yeni bir koşul gerekiyorsa bunu ayrı bir alan olarak sakla. Farklı türde erişimler eklerken `validateAccess` içindeki mevcut başlık ve öneri seçimini de genişlet.
4. Yeni bir binary alan eklediysen kaydetme ve okuma sırasını eşleştir. İndeks sınırlarını kontrol et ve cache sürümünü artır.
5. Uygun kontrol fonksiyonunda önce verinin bilindiğini doğrula. İhlal varsa `reportIssue` çağrısına kaynak node’unu, çağrıyı, VUID indeksini ve yerel kural kimliğini ver.
6. Geçerli örnek, hatalı örnek, bilinmeyen veri, eksik SDK kaydı ve binary’den yeniden yükleme için test ekle. Bir alan iki çağrı arasında değişebiliyorsa bu sırayı da test et.

## Testleri çalıştırma

[debugger_tests.cpp](tests/debugger_tests.cpp) UI açmadan gerçek SDK verisiyle çalışır. Proje kökünde Visual Studio **x64 Native Tools Command Prompt** üzerinden şu komutları kullanabilirsin.

```bat
if not exist build\debugger-tests mkdir build\debugger-tests
cl /nologo /std:c++20 /EHsc /O2 /D_CRT_SECURE_NO_WARNINGS /Ithree-party /Fobuild\debugger-tests\ /Febuild\debugger-tests\debugger_tests.exe tests\debugger_tests.cpp src\parser\XMLParsing.cpp three-party\pugixml\pugixml.cpp src\parser\VKACustomParser\VKALexer.cpp src\parser\VKACustomParser\VKAParser.cpp src\parser\VKACustomParser\VKAResource.cpp src\parser\VKACustomParser\VKADebugger.cpp src\parser\VKACustomParser\VKASpecCache.cpp src\parser\VKACustomParser\VKAValidUsage.cpp
build\debugger-tests\debugger_tests.exe
```

İsteğe bağlı ilk argüman olarak bir kaynak klasörü verildiğinde doğrudan o klasördeki `.cpp` dosyaları da analiz edilir. Test, eksik ve bozuk JSON’u özellikle denediği için sonda beklenen cache hata mesajları görülebilir. Başarısız kontrol `FAILED` yazar ve program 1 döner.

## Analizin sınırları

- Kontroller doğrudan gözlenebilen Vulkan C API çağrılarına bağlıdır. Kullanılmayan bir struct üzerinde tek başına yanlış değer yazılması çağrı hatası üretmez.
- Bu parser C++ dilinin tamamını, Vulkan-Hpp overload’larını, makro açılımlarını veya bütün kontrol akışı yollarını çözmez. Harici fonksiyonların yaptığı yazmalar gözden kaçabilir.
- Yan dosya desteği tek tanımlı, parametresiz, basit dönüşlü wrapper’larla sınırlıdır. Karmaşık dönüşler, başka wrapper’a devirler, parametreyle doldurma ve dışarıya taşınan pointer’lar için tam veri akışı yoktur.
- Üye ve parametre maskeleri 64 girişle sınırlıdır. Dizi sayaçları ve tekil adresler izlenir. Her dizi elemanının içeriği veya bütün `pNext` zinciri çıkarılmaz.
- Erişim ve stage kuralları tabloda belirtilen synchronization2 örnekleriyle sınırlıdır. Eski `vkCmdPipelineBarrier` çağrısında struct kontrolleri çalışır. Tüm GPU komutları arasındaki kaynak çakışmaları, queue sahiplik transferi ve render pass bağımlılıkları modellenmez.
- Handle ömrü sezgiseldir. Dönüş kodunun başarı yolunu, sınıfa devredilen sahipliği veya başka dosyadaki bütün serbest bırakmaları kanıtlamaz. Sıfır bulgu, kodun Vulkan kurallarının tamamına uyduğunu garanti etmez.
