# RepoGuard

RepoGuard 1.0.0 kontroluje integritu a bezpečnost vývojového prostředí s Gitem ve Windows 11 x64. Místní skener, sledování a chráněné spuštění fungují offline. Volitelný GitHub Inspector čte údaje z vybraného repozitáře a větve. [English](README.md)

Kampaň AI Hulud ukázala, jak se repozitáře, automatizace sestavení a nástroje agentů mohou stát součástí útoku na dodavatelský řetězec. RepoGuard pomáhá tyto oblasti prověřit před prací a spuštěním agenta. Používá známé indikátory, heuristiky a srovnání s výchozím stavem. Pokrytí detekce je omezené. [Analýza AIR Research Lab](https://www.air.security/blog-posts/ai-hulud) · [Navazující analýza GitGuardian](https://blog.gitguardian.com/ai-hulud-reused-github-accounts/)

## Instalace a první použití

Stáhněte instalátor nebo přenosný balíček z [vydání RepoGuard 1.0.0](https://github.com/barraka007-coder/RepoGuard/releases/tag/v1.0.0). Spusťte **RepoGuard-v1.0.0-Setup-x64.exe** jako běžný uživatel nebo rozbalte **RepoGuard-v1.0.0-Portable-x64.zip** a spusťte **RepoGuard.exe** vedle souboru **rules.tsv**. Porovnejte SHA-256 balíčku s **SHA256SUMS.txt**. První balíčky jsou nepodepsané. Přenosná i instalovaná aplikace sdílejí místní nastavení a výchozí stavy stejného uživatele.

## Sestavení ze zdrojového kódu

Sestavení vyžaduje Visual Studio C++ Build Tools, Windows SDK a CMake. V prostředí Developer PowerShell spusťte:

    cmake -S . -B build -A x64
    cmake --build build --config Release
    ctest --test-dir build -C Release --output-on-failure

Spusťte build/Release/RepoGuard.exe a ponechte pravidla rules.tsv vedle aplikace. Tlačítkem **Procházet…** vyberte místní složku nebo zadejte cestu ručně. **Přidat repozitář** přidá vybranou složku, pokud je repozitářem Gitu. **Hledat ve složce** najde repozitáře i v podadresářích. Obě tlačítka při prázdném poli otevřou dialog pro výběr složky. Vyberte repozitář a spusťte kontrolu. Projděte nálezy a případně povolte jednotlivé externí cesty. Výchozí stav schvalujte až po přezkoumání výsledků. Výchozí stav zaznamenává pozorované soubory a ani prázdný seznam nálezů nedokládá bezpečnost.

Tlačítkem **Sledovat** zapnete sledování vybraného repozitáře. U právě zobrazeného repozitáře se oznámení o změně objeví ihned a po krátkém sloučení událostí se obnoví výsledky kontroly. Sledovat lze až osm repozitářů. Po novém spuštění RepoGuard obnoví sledování dostupných složek. Bez schváleného výchozího stavu může sledování srovnávat změny s první úplnou kontrolou z aktuální relace.

Sledování pokrývá místní složku repozitáře a její podadresáře. Po přesunu repozitáře přidejte novou cestu a zapněte sledování znovu. Externí soubory včetně povolených metadat worktree se kontrolují při změně uvnitř repozitáře nebo při ruční kontrole.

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
