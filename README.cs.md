# RepoGuard

RepoGuard kontroluje integritu a bezpečnost vývojového prostředí s Gitem ve Windows 11 x64. Místní skener, sledování a chráněné spuštění fungují offline. Volitelný GitHub Inspector čte údaje z vybraného repozitáře a větve. [English](README.md)

Kampaň AI Hulud ukázala, jak se repozitáře, automatizace sestavení a nástroje agentů mohou stát součástí útoku na dodavatelský řetězec. RepoGuard pomáhá tyto oblasti prověřit před prací a spuštěním agenta. Používá známé indikátory, heuristiky a srovnání s výchozím stavem. Pokrytí detekce je omezené. [Analýza AIR Research Lab](https://www.air.security/blog-posts/ai-hulud) · [Navazující analýza GitGuardian](https://blog.gitguardian.com/ai-hulud-reused-github-accounts/)

## Instalace a první použití

Spusťte instalátor x64 jako běžný uživatel nebo rozbalte přenosný balíček a spusťte **RepoGuard.exe** vedle souboru **rules.tsv**. Porovnejte SHA-256 balíčku s **SHA256SUMS.txt**. První balíčky jsou nepodepsané. Přenosná i instalovaná aplikace sdílejí místní nastavení a výchozí stavy stejného uživatele. [Vydané balíčky](https://github.com/barraka007-coder/RepoGuard/releases/latest)

## Sestavení ze zdrojového kódu

Sestavení vyžaduje Visual Studio C++ Build Tools, Windows SDK a CMake. V prostředí Developer PowerShell spusťte:

    cmake -S . -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

Spusťte build/Release/RepoGuard.exe a ponechte pravidla rules.tsv vedle aplikace. Tlačítkem **Procházet…** vyberte repozitář nebo jeho nadřazenou složku, případně zadejte cestu ručně. **Přidat repozitáře** přidá repozitář na dané cestě nebo najde repozitáře v nadřazené složce, například `E:\GitHub`. **Hledat ve složce** kontroluje i repozitáře vnořené uvnitř jiných repozitářů. Obě tlačítka při prázdném poli otevřou dialog pro výběr složky. Pro jednotlivou kontrolu vyberte jeden repozitář. Projděte nálezy a případně povolte jednotlivé externí cesty. Výchozí stav schvalujte až po přezkoumání výsledků. Výchozí stav zaznamenává pozorované soubory a ani prázdný seznam nálezů nedokládá bezpečnost.

V seznamu **Nalezené repozitáře** vyberte jednu nebo více položek pomocí Ctrl či Shift a klikněte na **Sledovat**. **Ukončit sledování** vrátí vybrané položky ze sledovaných mezi nalezené. Tlačítko **Odebrat** vyřadí vybrané položky z evidence RepoGuardu a zachová jejich složky i výchozí stavy. U právě zobrazeného repozitáře se oznámení o změně objeví ihned a po krátkém sloučení událostí se obnoví výsledky kontroly. Tlačítko **Sledovat složku** jedním krokem najde a zapne sledování všech dostupných repozitářů uvnitř zadané složky. Když do ní přidáte další repozitáře, spusťte tuto akci znovu. Po novém spuštění RepoGuard obnoví sledování dostupných složek. Bez schváleného výchozího stavu může sledování srovnávat změny s první úplnou kontrolou z aktuální relace.

Pro hromadné schválení označte více položek v seznamu **Sledované repozitáře** nebo v něm stiskněte Ctrl+A. Tlačítko **Schválit výchozí stavy** připraví přehled po repozitářích. Podrobnosti otevřete dvojklikem na řádek nebo klávesou Enter. Zvolte **Potvrdit výchozí stavy** pro celou skupinu. Při změně repozitáře nebo neúplné kontrole je potřeba nová kontrola. Fajfka u repozitáře označuje uložený výchozí stav.

Sledování pokrývá místní složku repozitáře a její podadresáře. Po přesunu repozitáře přidejte novou cestu a zapněte sledování znovu. Externí soubory včetně povolených metadat worktree se kontrolují při změně uvnitř repozitáře nebo při ruční kontrole.

Kapacita verze 1.0.6: **10 000 repozitářů**, **1 000 000 kontrolovaných souborů na repozitář**, **1 000 000 nálezů** a textová analýza souborů do **16 MiB**. Ukládání výchozích stavů i hromadné přezkoumání používají stejné limity. Jde o maximální kapacity, nikoli o záruku výkonu při jejich úplném využití. Větší soubory se celé hashují, ale neúplná textová analýza brání schválení nového výchozího stavu. [Podrobné limity](docs/CAPACITY.md)

Verze 1.0.7 navíc čte podporovaná deklarovaná kódování Pythonu včetně Big5 a eviduje místní symbolické odkazy typu pytest current bez jejich následování. Jejich skutečný sousední cíl musí být samostatně zkontrolován. Nepodporovaná kódování a nebezpečné odkazy nadále znamenají neúplnou kontrolu. [Podrobné hranice podpory](docs/COMPATIBILITY.md)

## Chráněné spuštění CLI Codex

Vyberte repozitář a klikněte na **Spustit agenta**. Při prvním použití vyberte důvěryhodné samostatné CLI Codex pro Windows v nabídce **Nastavení → Agent…**. Aplikace zkusí pevně určené místní instalační cesty a uloží otisk vybraného souboru. Po aktualizaci CLI vyberte nový soubor znovu.

Pokud máte zatím jen desktopový Codex ve WindowsApps, stáhněte úplný balíček `codex-package-x86_64-pc-windows-msvc.tar.gz`. Rozbalte jej do vlastní složky mimo Git repozitáře a v Nastavení vyberte `bin/codex.exe` uvnitř rozbaleného balíčku. Ponechte související soubory v původní struktuře, aby Codex našel vlastní nástroje včetně sandboxu. [Oficiální vydání Codexu](https://github.com/openai/codex/releases/latest)

Úplná kontrola bez nevyřešených nálezů otevře interaktivní relaci Codexu. Při zamítnutí zkontrolujte seznam nálezů. Povolení externí cesty umožní její čtení při kontrole. Výjimka pro podezřelý nález platí pro zobrazený otisk a jedno spuštění. Výchozí stav lze schválit po běžné kontrole.

Sledování relace informuje o nových změnách na disku. RepoGuard spouští samostatnou relaci CLI a sleduje proces, který sám založil. [Rozsah zabezpečení](docs/THREAT_MODEL.md#guarded-launch)

## Kontrola GitHubu

Zvolte **Zkontrolovat GitHub** a potvrďte předvyplněný repozitář nebo zadejte adresu či `vlastník/repozitář`. RepoGuard použije sledovanou vzdálenou větev místního projektu, pokud ji zjistí z metadat Gitu. Použití výchozí větve ve výsledku označí. Přehled a podrobnosti ukazují rozsah, datum a přesný SHA commitu. Projděte výsledky a volbou **Schválit stav GitHubu** uložte samostatný výchozí stav.

Veřejné repozitáře lze kontrolovat anonymně. Pro soukromý repozitář vytvořte krátkodobý fine-grained PAT omezený na vybrané repozitáře, s oprávněním **Contents: read** a výchozím **Metadata: read**. Zadejte jej v nabídce **Nastavení → Token GitHubu**. Volitelně jej uložíte ve Správci přihlašovacích údajů Windows a ze stejného dialogu ho můžete odstranit. Podrobnosti o ochraně větve se načítají, pokud je stávající oprávnění dovolují. Nedostupné údaje zůstávají neověřené. [Oprávnění tokenů GitHubu](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/managing-your-personal-access-tokens)

## Sledování v oznamovací oblasti

Minimalizací okna ponecháte místní sledování zapnuté. Nabídka ikony obsahuje **Otevřít RepoGuard** a **Ukončit**. Volba **Nastavení → Spouštět při přihlášení do Windows** je původně vypnutá. Po zapnutí se aplikace zobrazí jako ikona a obnoví sledování dostupných složek. Vzdálená kontrola a spuštění agenta nadále vyžadují vlastní uživatelský pokyn.

Viz [architektura](ARCHITECTURE.md), [model hrozeb](docs/THREAT_MODEL.md) a [pravidla](docs/DETECTION_RULES.md).

[Licence MIT](LICENSE) · [Přispívání do projektu](CONTRIBUTING.md) · [Hlášení zranitelností](SECURITY.md)
