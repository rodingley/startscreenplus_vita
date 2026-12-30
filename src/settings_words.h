// The settings page's words, in each of the Vita's 20 languages
// (settings_page.cpp shows them; tests/settings/test_words.cpp checks them).
//
// To add one: a WORD with its id (kPage's msg_ssp_<id>) and its text in each
// language, in the order below, or a SAME when it is the same in all of them.
// The build stops when one is missing. "Sony's own words" are the strings of
// Sony's own files (3.65's .rco files) in that language; three are Sony's word
// from another place, the one in the matching place being wrong here (Danish
// Notifications, Chinese Default).
#pragma once

// In the order of the Vita's language setting (/CONFIG/SYSTEM/language).
enum { LANG_ENGLISH_US = 1, kLanguages = 20 };

struct Words {
    const char* id;
    const char16_t* text[kLanguages];
};

#define SAME(id, t) {id, {t, t, t, t, t, t, t, t, t, t, t, t, t, t, t, t, t, t, t, t}}

const Words kWords[] = {
    SAME("start_screen_plus", u"Start Screen Plus"),
    // Sony's own words.
    {"music",
     {
         u"ミュージック",  // Japanese
         u"Music",  // English (United States)
         u"Musique",  // French
         u"Música",  // Spanish
         u"Musik",  // German
         u"Musica",  // Italian
         u"Muziek",  // Dutch
         u"Música",  // Portuguese (Portugal)
         u"Музыка",  // Russian
         u"음악",  // Korean
         u"音樂",  // Chinese (traditional)
         u"音乐",  // Chinese (simplified)
         u"Musiikki",  // Finnish
         u"Musik",  // Swedish
         u"Musik",  // Danish
         u"Musikk",  // Norwegian
         u"Muzyka",  // Polish
         u"Música",  // Portuguese (Brazil)
         u"Music",  // English (United Kingdom)
         u"Müzik",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"music_hint",
     {
         u"再生中の曲と操作ボタンをスタート画面に表示します。",  // Japanese
         u"Displays the song that is playing and its controls on the start screen.",  // English (United States)
         u"Affiche la chanson en cours de lecture et ses commandes sur l'écran de démarrage.",  // French
         u"Muestra la canción que se está reproduciendo y sus controles en la pantalla inicial.",  // Spanish
         u"Zeigt das aktuell wiedergegebene Lied und seine Steuerung auf dem Startbildschirm an.",  // German
         u"Visualizza il brano in riproduzione e i relativi comandi nella schermata iniziale.",  // Italian
         u"Geeft het nummer dat wordt afgespeeld en de bediening ervan weer op het startscherm.",  // Dutch
         u"Apresenta a canção em reprodução e os respetivos controlos no ecrã inicial.",  // Portuguese (Portugal)
         u"Отображение воспроизводимой песни и кнопок управления на экране запуска.",  // Russian
         u"재생 중인 곡과 조작 버튼을 시작 화면에 표시합니다.",  // Korean
         u"在開始畫面上顯示播放中的樂曲及操作按鈕。",  // Chinese (traditional)
         u"在开始画面上显示播放中的歌曲及操作按键。",  // Chinese (simplified)
         u"Näyttää toistettavan kappaleen ja sen ohjauspainikkeet käynnistysnäytössä.",  // Finnish
         u"Visar låten som spelas upp och dess kontroller på startskärmen.",  // Swedish
         u"Viser den sang, der afspilles, og dens betjeningsknapper på startskærmen.",  // Danish
         u"Viser sangen som spilles av, og avspillingskontrollene på startskjermen.",  // Norwegian
         u"Wyświetla odtwarzany utwór i elementy sterujące na ekranie początkowym.",  // Polish
         u"Exibe a música em reprodução e seus controles na tela inicial.",  // Portuguese (Brazil)
         u"Displays the song that is playing and its controls on the start screen.",  // English (United Kingdom)
         u"Çalan şarkıyı ve kontrollerini başlangıç ekranında görüntüler.",  // Turkish
     }},
    // Sony's own words.
    {"notifications",
     {
         u"お知らせ",  // Japanese
         u"Notifications",  // English (United States)
         u"Notifications",  // French
         u"Notificaciones",  // Spanish
         u"Mitteilungen",  // German
         u"Notifiche",  // Italian
         u"Meldingen",  // Dutch
         u"Notificações",  // Portuguese (Portugal)
         u"Уведомления",  // Russian
         u"알림",  // Korean
         u"最新資訊",  // Chinese (traditional)
         u"最新资讯",  // Chinese (simplified)
         u"Ilmoitukset",  // Finnish
         u"Notiser",  // Swedish
         u"Meddelelser",  // Danish
         u"Varslinger",  // Norwegian
         u"Powiadomienia",  // Polish
         u"Notificações",  // Portuguese (Brazil)
         u"Notifications",  // English (United Kingdom)
         u"Bildirimler",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"notifications_hint",
     {
         u"お知らせをスタート画面に表示します。この設定をオフにすると、スタート画面にお知らせは表示されません。",  // Japanese
         u"Displays notifications on the start screen. If you turn this setting off, notifications will not be displayed on the start screen.",  // English (United States)
         u"Affiche les notifications sur l'écran de démarrage. Si vous désactivez ce paramètre, les notifications ne s'afficheront pas sur l'écran de démarrage.",  // French
         u"Muestra las notificaciones en la pantalla inicial. Si desactivas este ajuste, las notificaciones no se mostrarán en la pantalla inicial.",  // Spanish
         u"Zeigt Mitteilungen auf dem Startbildschirm an. Wenn du diese Einstellung ausschaltest, werden auf dem Startbildschirm keine Mitteilungen angezeigt.",  // German
         u"Visualizza le notifiche nella schermata iniziale. Se disattivi questa impostazione, le notifiche non saranno visualizzate nella schermata iniziale.",  // Italian
         u"Geeft meldingen weer op het startscherm. Als je deze instelling uitschakelt, worden er geen meldingen weergegeven op het startscherm.",  // Dutch
         u"Apresenta as notificações no ecrã inicial. Se desativar esta definição, as notificações não serão apresentadas no ecrã inicial.",  // Portuguese (Portugal)
         u"Отображение уведомлений на экране запуска. Если отключить данный параметр, уведомления не будут отображаться на экране запуска.",  // Russian
         u"알림을 시작 화면에 표시합니다. 이 설정을 끄기로 하면 시작 화면에 알림이 표시되지 않습니다.",  // Korean
         u"在開始畫面上顯示最新資訊。若停用此設定，開始畫面上將不會顯示最新資訊。",  // Chinese (traditional)
         u"在开始画面上显示最新资讯。若关闭此设定，开始画面上将不会显示最新资讯。",  // Chinese (simplified)
         u"Näyttää ilmoitukset käynnistysnäytössä. Jos poistat tämän asetuksen käytöstä, ilmoituksia ei näytetä käynnistysnäytössä.",  // Finnish
         u"Visar notiser på startskärmen. Om du stänger av det här alternativet visas inga notiser på startskärmen.",  // Swedish
         u"Viser meddelelser på startskærmen. Hvis du deaktiverer denne indstilling, vises der ingen meddelelser på startskærmen.",  // Danish
         u"Viser varslinger på startskjermen. Hvis du slår av denne innstillingen, vises ingen varslinger på startskjermen.",  // Norwegian
         u"Wyświetla powiadomienia na ekranie początkowym. Po wyłączeniu tego ustawienia powiadomienia nie będą wyświetlane na ekranie początkowym.",  // Polish
         u"Exibe as notificações na tela inicial. Se você desativar essa configuração, as notificações não serão exibidas na tela inicial.",  // Portuguese (Brazil)
         u"Displays notifications on the start screen. If you turn this setting off, notifications will not be displayed on the start screen.",  // English (United Kingdom)
         u"Bildirimleri başlangıç ekranında görüntüler. Bu seçeneği kapalı olarak ayarlarsanız, bildirimler başlangıç ekranında görüntülenmez.",  // Turkish
     }},
    // "Primary" as Sony says it in each language ("Primary Email Account",
    // "Primary CardDAV Account"); the rest in Sony's way of saying it.
    {"primary_panel",
     {
         u"第1のパネル",  // Japanese
         u"Primary Panel",  // English (United States)
         u"Panneau principal",  // French
         u"Panel principal",  // Spanish
         u"Primäres Panel",  // German
         u"Pannello primario",  // Italian
         u"Primair paneel",  // Dutch
         u"Painel principal",  // Portuguese (Portugal)
         u"Основная панель",  // Russian
         u"기본 패널",  // Korean
         u"第1個面板",  // Chinese (traditional)
         u"首位面板",  // Chinese (simplified)
         u"Ensisijainen paneeli",  // Finnish
         u"Primär panel",  // Swedish
         u"Primært panel",  // Danish
         u"Primært panel",  // Norwegian
         u"Podstawowy panel",  // Polish
         u"Painel principal",  // Portuguese (Brazil)
         u"Primary Panel",  // English (United Kingdom)
         u"Birincil Panel",  // Turkish
     }},
    {"primary_panel_hint",
     {
         u"ミュージックとお知らせを両方表示するときに、スタート画面の主な位置にどちらを表示するかを設定します。",  // Japanese
         u"Sets whether music or notifications are displayed in the primary position on the start screen when both are displayed.",  // English (United States)
         u"Définit si la musique ou les notifications s'affichent à l'emplacement principal de l'écran de démarrage lorsque les deux sont affichées.",  // French
         u"Establece si la música o las notificaciones se muestran en la posición principal de la pantalla inicial cuando se muestran ambas.",  // Spanish
         u"Bestimmt, ob Musik oder Mitteilungen an der Hauptposition des Startbildschirms angezeigt werden, wenn beide angezeigt werden.",  // German
         u"Imposta se visualizzare la musica o le notifiche nella posizione principale della schermata iniziale quando sono visualizzate entrambe.",  // Italian
         u"Stelt in of de muziek of de meldingen op de hoofdpositie van het startscherm worden weergegeven als beide worden weergegeven.",  // Dutch
         u"Define se a música ou as notificações são apresentadas na posição principal do ecrã inicial quando ambas são apresentadas.",  // Portuguese (Portugal)
         u"Настройка того, что отображается на основном месте экрана запуска, когда отображаются и музыка, и уведомления.",  // Russian
         u"음악과 알림이 모두 표시될 때 시작 화면의 기본 위치에 어느 쪽을 표시할지 설정합니다.",  // Korean
         u"設定同時顯示音樂及最新資訊時，在開始畫面的主要位置上顯示哪一個。",  // Chinese (traditional)
         u"设定同时显示音乐及最新资讯时，在开始画面的主要位置上显示哪一个。",  // Chinese (simplified)
         u"Määrittää, näytetäänkö käynnistysnäytön pääpaikassa musiikki vai ilmoitukset, kun molemmat näytetään.",  // Finnish
         u"Anger om musiken eller notiserna visas på huvudplatsen på startskärmen när båda visas.",  // Swedish
         u"Indstiller, om musikken eller meddelelserne vises på hovedpladsen på startskærmen, når begge vises.",  // Danish
         u"Innstiller om musikken eller varslingene vises på hovedplassen på startskjermen når begge vises.",  // Norwegian
         u"Ustawia, czy w głównym miejscu ekranu początkowego wyświetlana jest muzyka, czy powiadomienia, gdy wyświetlane są oba elementy.",  // Polish
         u"Configura se a música ou as notificações são exibidas na posição principal da tela inicial quando ambas são exibidas.",  // Portuguese (Brazil)
         u"Sets whether music or notifications are displayed in the primary position on the start screen when both are displayed.",  // English (United Kingdom)
         u"Her ikisi de görüntülendiğinde, başlangıç ekranının ana konumunda müziğin mi yoksa bildirimlerin mi görüntüleneceğini belirler.",  // Turkish
     }},
    // "Opacity" as Sony says it in each language ("Window Opacity").
    {"glass",
     {
         u"パネルの不透明度",  // Japanese
         u"Panel Opacity",  // English (United States)
         u"Opacité des panneaux",  // French
         u"Opacidad de los paneles",  // Spanish
         u"Paneldeckkraft",  // German
         u"Opacità pannelli",  // Italian
         u"Ondoorzichtigheid van panelen",  // Dutch
         u"Opacidade dos painéis",  // Portuguese (Portugal)
         u"Непрозрачность панелей",  // Russian
         u"패널의 불투명도",  // Korean
         u"面板的不透明度",  // Chinese (traditional)
         u"面板的不透明度",  // Chinese (simplified)
         u"Paneelien läpikuultavuus",  // Finnish
         u"Genomskinlighet för paneler",  // Swedish
         u"Panelernes uigennemsigtighed",  // Danish
         u"Panelopasitet",  // Norwegian
         u"Nieprzezroczystość paneli",  // Polish
         u"Opacidade dos painéis",  // Portuguese (Brazil)
         u"Panel Opacity",  // English (United Kingdom)
         u"Panel Saydamlığı",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words (but the passcode's: power_manage_plugin 0x2CD8FFB3).
    {"glass_hint",
     {
         u"ミュージックとお知らせのパネル、パスコードのボタンの濃さを設定します。カスタムテーマを使用しているときは、テーマの色が優先されます。",  // Japanese
         u"Sets how dark the music and notifications panels and the passcode buttons are. If you use a custom theme, the colors of the theme are used instead.",  // English (United States)
         u"Définit l'opacité des panneaux de la musique et des notifications, et des touches du code. Si vous utilisez un thème personnalisé, les couleurs du thème sont utilisées.",  // French
         u"Establece la opacidad de los paneles de la música y las notificaciones, y de los botones de la clave. Si usas un tema personalizado, se usarán los colores del tema.",  // Spanish
         u"Bestimmt, wie dunkel die Panels von Musik und Mitteilungen und die Tasten für den Passcode sind. Bei einem benutzerdefinierten Design werden dessen Farben verwendet.",  // German
         u"Imposta l'opacità dei pannelli della musica e delle notifiche e dei tasti del codice d'accesso. Se usi un tema personalizzato, vengono usati i colori del tema.",  // Italian
         u"Stelt in hoe donker de panelen van de muziek en meldingen en de toetsen van de toegangscode zijn. Bij een aangepast thema worden de kleuren van het thema gebruikt.",  // Dutch
         u"Define a opacidade dos painéis da música e das notificações e dos botões do código de acesso. Se utilizar um tema personalizado, serão utilizadas as cores do tema.",  // Portuguese (Portugal)
         u"Настройка затемнения панелей музыки и уведомлений и кнопок секретного кода. Если используется пользовательская тема, применяются цвета темы.",  // Russian
         u"음악과 알림의 패널, 비밀번호 버튼을 얼마나 어둡게 할지 설정합니다. 사용자 정의 테마를 사용하는 경우 테마의 색이 적용됩니다.",  // Korean
         u"設定音樂及最新資訊的面板、通行碼按鍵的深淺。使用自訂主題時，將套用主題的顏色。",  // Chinese (traditional)
         u"设定音乐及最新资讯的面板、通行码按键的深浅。使用定制主题时，将应用主题的颜色。",  // Chinese (simplified)
         u"Määrittää, kuinka tummia musiikin ja ilmoitusten paneelit ja salakoodin painikkeet ovat. Jos käytät mukautettua teemaa, käytetään teeman värejä.",  // Finnish
         u"Anger hur mörka panelerna för musiken och notiserna och säkerhetskodens knappar är. Om du använder ett anpassat tema används temats färger i stället.",  // Swedish
         u"Indstiller, hvor mørke panelerne for musikken og meddelelserne og adgangskodens knapper er. Hvis du bruger et brugerdefineret tema, bruges temaets farver i stedet.",  // Danish
         u"Innstiller hvor mørke panelene for musikken og varslingene og sikkerhetskodens knapper er. Hvis du bruker et brukerdefinert tema, brukes temaets farger i stedet.",  // Norwegian
         u"Ustawia stopień przyciemnienia paneli muzyki i powiadomień oraz przycisków kodu dostępu. Jeśli używany jest motyw niestandardowy, stosowane są kolory motywu.",  // Polish
         u"Configura a opacidade dos painéis da música e das notificações e dos botões do código de acesso. Se você usar um tema personalizado, as cores do tema serão usadas.",  // Portuguese (Brazil)
         u"Sets how dark the music and notifications panels and the passcode buttons are. If you use a custom theme, the colours of the theme are used instead.",  // English (United Kingdom)
         u"Müzik ve bildirim panellerinin ve geçiş kodu düğmelerinin ne kadar koyu olacağını belirler. Özel bir tema kullanıyorsanız, temanın renkleri kullanılır.",  // Turkish
     }},
    SAME("glass_light", u"25%"),
    SAME("glass_standard", u"50%"),
    SAME("glass_dark", u"75%"),
    SAME("glass_solid", u"100%"),
    SAME("glass_clear", u"0%"),
    // Sony has no name for the picture behind the peel. Its word for such a
    // picture is background ("Home Screen Backgrounds"), never wallpaper; its
    // verb for the peel is the one in topmenu_plugin's "To close an application,
    // peel the LiveArea screen". Here the two are put together, but not in
    // French, where that reads badly: there it is a plain background image.
    {"wallpaper",
     {
         u"はがしたときの背景",  // Japanese
         u"Peel Background",  // English (United States)
         u"Image d'arrière-plan",  // French
         u"Fondo al tirar de la pantalla",  // Spanish
         u"Hintergrund beim Blättern",  // German
         u"Sfondo quando tiri giù la schermata",  // Italian
         u"Achtergrond bij het bladeren",  // Dutch
         u"Fundo ao folhear o ecrã",  // Portuguese (Portugal)
         u"Фон при стягивании экрана",  // Russian
         u"화면을 벗길 때의 배경",  // Korean
         u"撕下畫面時的背景",  // Chinese (traditional)
         u"撕下画面时的背景",  // Chinese (simplified)
         u"Taustakuva pyyhkäistäessä",  // Finnish
         u"Bakgrund när skärmen dras bort",  // Swedish
         u"Baggrund når skærmen trækkes",  // Danish
         u"Bakgrunn når du blar skjermen",  // Norwegian
         u"Tło podczas zdejmowania ekranu",  // Polish
         u"Plano de fundo ao levantar a tela",  // Portuguese (Brazil)
         u"Peel Background",  // English (United Kingdom)
         u"Soyulan Ekranın Arka Planı",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"wallpaper_hint",
     {
         u"スタート画面をはがしたときと、パスコードを入力するときに表示する画像を設定します。",  // Japanese
         u"Sets the image displayed behind the start screen when you peel it, and when you enter the passcode.",  // English (United States)
         u"Définit l'image affichée derrière l'écran de démarrage lorsque vous le tirez, et lorsque vous saisissez le code.",  // French
         u"Establece la imagen que se muestra detrás de la pantalla inicial al tirar de ella y al introducir la clave.",  // Spanish
         u"Bestimmt das Bild, das hinter dem Startbildschirm angezeigt wird, wenn du ihn blätterst und wenn du den Passcode eingibst.",  // German
         u"Imposta l'immagine visualizzata dietro la schermata iniziale quando la tiri giù e quando inserisci il codice d'accesso.",  // Italian
         u"Stelt de afbeelding in die achter het startscherm wordt weergegeven als je het bladert en als je de toegangscode invoert.",  // Dutch
         u"Define a imagem apresentada por trás do ecrã inicial ao folheá-lo e ao introduzir o código de acesso.",  // Portuguese (Portugal)
         u"Настройка изображения, которое отображается за экраном запуска, когда вы его стягиваете, и при вводе секретного кода.",  // Russian
         u"시작 화면을 벗길 때와 비밀번호를 입력할 때 표시되는 이미지를 설정합니다.",  // Korean
         u"設定撕下開始畫面時及輸入通行碼時顯示的圖像。",  // Chinese (traditional)
         u"设定撕下开始画面时及输入通行码时显示的图像。",  // Chinese (simplified)
         u"Määrittää kuvan, joka näkyy käynnistysnäytön takana, kun pyyhkäiset sitä ja kun annat salakoodin.",  // Finnish
         u"Anger bilden som visas bakom startskärmen när du drar bort den och när du anger säkerhetskoden.",  // Swedish
         u"Indstiller det billede, der vises bag startskærmen, når du trækker den, og når du indtaster adgangskoden.",  // Danish
         u"Innstiller bildet som vises bak startskjermen når du blar den, og når du taster inn sikkerhetskoden.",  // Norwegian
         u"Ustawia obraz wyświetlany za ekranem początkowym podczas jego zdejmowania oraz podczas wprowadzania kodu dostępu.",  // Polish
         u"Configura a imagem exibida atrás da tela inicial quando você a levanta e quando insere o código de acesso.",  // Portuguese (Brazil)
         u"Sets the image displayed behind the start screen when you peel it, and when you enter the passcode.",  // English (United Kingdom)
         u"Başlangıç ekranını soyduğunuzda arkasında ve geçiş kodunu girdiğinizde gösterilen görüntüyü belirler.",  // Turkish
     }},
    // Sony's own words.
    {"wallpaper_default",
     {
         u"オリジナル",  // Japanese
         u"Default",  // English (United States)
         u"Par défaut",  // French
         u"Predeterminado",  // Spanish
         u"Standard",  // German
         u"Predefinita",  // Italian
         u"Standaard",  // Dutch
         u"Predefinição",  // Portuguese (Portugal)
         u"По умолчанию",  // Russian
         u"오리지널",  // Korean
         u"預設",  // Chinese (traditional)
         u"默认",  // Chinese (simplified)
         u"Oletus",  // Finnish
         u"Standardinställning",  // Swedish
         u"Standard",  // Danish
         u"Standard",  // Norwegian
         u"Domyślnie",  // Polish
         u"Padrão",  // Portuguese (Brazil)
         u"Default",  // English (United Kingdom)
         u"Varsayılan",  // Turkish
     }},
    // Sony's own words.
    {"wallpaper_home",
     {
         u"ホーム画面",  // Japanese
         u"Home Screen",  // English (United States)
         u"Écran d'accueil",  // French
         u"Pantalla de inicio",  // Spanish
         u"Home-Bildschirm",  // German
         u"Schermata principale",  // Italian
         u"Beginscherm",  // Dutch
         u"Ecrã de início",  // Portuguese (Portugal)
         u"Начальный экран",  // Russian
         u"홈 화면",  // Korean
         u"主頁畫面",  // Chinese (traditional)
         u"主画面",  // Chinese (simplified)
         u"Aloitusnäyttö",  // Finnish
         u"Hemskärm",  // Swedish
         u"Hjemmeskærm",  // Danish
         u"Hjem-skjerm",  // Norwegian
         u"Ekran główny",  // Polish
         u"Tela principal",  // Portuguese (Brazil)
         u"Home Screen",  // English (United Kingdom)
         u"Giriş Ekranı",  // Turkish
     }},
    // Sony's own words.
    {"wallpaper_own",
     {
         u"画像",  // Japanese
         u"Image",  // English (United States)
         u"Image",  // French
         u"Imagen",  // Spanish
         u"Bild",  // German
         u"Immagine",  // Italian
         u"Afbeelding",  // Dutch
         u"Imagem",  // Portuguese (Portugal)
         u"Изображение",  // Russian
         u"이미지",  // Korean
         u"圖像",  // Chinese (traditional)
         u"图像",  // Chinese (simplified)
         u"Kuva",  // Finnish
         u"Bild",  // Swedish
         u"Billede",  // Danish
         u"Bilde",  // Norwegian
         u"Obraz",  // Polish
         u"Imagem",  // Portuguese (Brazil)
         u"Image",  // English (United Kingdom)
         u"Görüntü",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"peel_zoom",
     {
         u"はがしたときのズーム",  // Japanese
         u"Peel Zoom",  // English (United States)
         u"Zoom après avoir tiré l'écran",  // French
         u"Zoom al tirar de la pantalla",  // Spanish
         u"Zoom beim Blättern",  // German
         u"Zoom quando tiri giù la schermata",  // Italian
         u"Zoomen bij het bladeren",  // Dutch
         u"Zoom ao folhear o ecrã",  // Portuguese (Portugal)
         u"Увеличение при стягивании экрана",  // Russian
         u"화면을 벗길 때 확대",  // Korean
         u"撕下畫面時放大",  // Chinese (traditional)
         u"撕下画面时放大",  // Chinese (simplified)
         u"Zoomaus pyyhkäistäessä",  // Finnish
         u"Zooma när skärmen dras bort",  // Swedish
         u"Zoom når skærmen trækkes",  // Danish
         u"Zoom når du blar skjermen",  // Norwegian
         u"Powiększenie po zdjęciu ekranu",  // Polish
         u"Zoom ao levantar a tela",  // Portuguese (Brazil)
         u"Peel Zoom",  // English (United Kingdom)
         u"Ekran Soyulunca Yakınlaştırma",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"peel_zoom_hint",
     {
         u"この設定をオンにすると、スタート画面をはがしたあとに、うしろの画像が拡大します。",  // Japanese
         u"If you turn this setting on, the image behind the start screen zooms in after you peel the screen.",  // English (United States)
         u"Si vous activez ce paramètre, l'image affichée derrière l'écran de démarrage s'agrandit une fois que vous l'avez tiré.",  // French
         u"Si activas este ajuste, la imagen que se muestra detrás de la pantalla inicial se amplía después de tirar de la pantalla.",  // Spanish
         u"Wenn du diese Einstellung einschaltest, wird das Bild hinter dem Startbildschirm vergrößert, nachdem du ihn geblättert hast.",  // German
         u"Se attivi questa impostazione, l'immagine dietro la schermata iniziale si ingrandisce dopo che hai tirato giù la schermata.",  // Italian
         u"Als je deze instelling inschakelt, wordt de afbeelding achter het startscherm vergroot nadat je het scherm hebt gebladerd.",  // Dutch
         u"Se ativar esta definição, a imagem por trás do ecrã inicial é ampliada depois de folhear o ecrã.",  // Portuguese (Portugal)
         u"Если включить данный параметр, изображение за экраном запуска увеличится после того, как вы стянете экран.",  // Russian
         u"이 설정을 켜기로 하면 시작 화면을 벗긴 후 뒤에 있는 이미지가 확대됩니다.",  // Korean
         u"若啟用此設定，撕下開始畫面後，其後方的圖像會放大。",  // Chinese (traditional)
         u"若启用此设定，撕下开始画面后，其后方的图像会放大。",  // Chinese (simplified)
         u"Jos otat tämän asetuksen käyttöön, käynnistysnäytön takana oleva kuva suurenee, kun olet pyyhkäissyt näyttöä.",  // Finnish
         u"Om du aktiverar det här alternativet zoomas bilden bakom startskärmen in när du har dragit bort skärmen.",  // Swedish
         u"Hvis du aktiverer denne indstilling, zoomes der ind på billedet bag startskærmen, når du har trukket skærmen.",  // Danish
         u"Hvis du slår på denne innstillingen, zoomes det inn på bildet bak startskjermen etter at du har bladd skjermen.",  // Norwegian
         u"Po włączeniu tego ustawienia obraz za ekranem początkowym powiększa się po zdjęciu ekranu.",  // Polish
         u"Se você ativar essa configuração, a imagem atrás da tela inicial será ampliada depois que você levantar a tela.",  // Portuguese (Brazil)
         u"If you turn this setting on, the image behind the start screen zooms in after you peel the screen.",  // English (United Kingdom)
         u"Bu seçeneği açık olarak ayarlarsanız, başlangıç ekranını soyduktan sonra arkasındaki görüntü yakınlaştırılır.",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words (the verb is Sony's, from
    // topmenu_plugin's "To close an application, peel the LiveArea screen").
    {"back_button",
     {
         u"ボタンではがす",  // Japanese
         u"Peel with Button",  // English (United States)
         u"Tirer l'écran avec une touche",  // French
         u"Tirar de la pantalla con un botón",  // Spanish
         u"Bildschirm mit Taste blättern",  // German
         u"Tira giù la schermata con un tasto",  // Italian
         u"Scherm met toets bladeren",  // Dutch
         u"Folhear o ecrã com um botão",  // Portuguese (Portugal)
         u"Стягивать экран кнопкой",  // Russian
         u"버튼으로 화면 벗기기",  // Korean
         u"用按鈕撕下畫面",  // Chinese (traditional)
         u"用按键撕下画面",  // Chinese (simplified)
         u"Pyyhkäise näyttöä näppäimellä",  // Finnish
         u"Dra bort skärmen med en knapp",  // Swedish
         u"Træk skærmen med en knap",  // Danish
         u"Bla skjermen med en knapp",  // Norwegian
         u"Zdejmij ekran przyciskiem",  // Polish
         u"Levantar a tela com um botão",  // Portuguese (Brazil)
         u"Peel with Button",  // English (United Kingdom)
         u"Ekranı Düğmeyle Soy",  // Turkish
     }},
    // In Sony's way of saying it, not Sony's own words.
    {"back_button_hint",
     {
         u"この設定をオンにすると、前の画面に戻るときに使うボタンを押し続けて、スタート画面をはがすこともできます。",  // Japanese
         u"If you turn this setting on, you can also peel the start screen by pressing and holding the button used to go back.",  // English (United States)
         u"Si vous activez ce paramètre, vous pouvez également tirer l'écran de démarrage en maintenant enfoncée la touche utilisée pour revenir en arrière.",  // French
         u"Si activas este ajuste, también puedes tirar de la pantalla inicial manteniendo pulsado el botón que se usa para volver atrás.",  // Spanish
         u"Wenn du diese Einstellung einschaltest, kannst du den Startbildschirm auch blättern, indem du die Taste zum Zurückkehren gedrückt hältst.",  // German
         u"Se attivi questa impostazione, puoi tirare giù la schermata iniziale anche tenendo premuto il tasto usato per tornare indietro.",  // Italian
         u"Als je deze instelling inschakelt, kun je het startscherm ook bladeren door de toets waarmee je teruggaat ingedrukt te houden.",  // Dutch
         u"Se ativar esta definição, também pode folhear o ecrã inicial mantendo premido o botão utilizado para retroceder.",  // Portuguese (Portugal)
         u"Если включить данный параметр, экран запуска можно также стянуть, нажав и удерживая кнопку, которая используется для возврата.",  // Russian
         u"이 설정을 켜기로 하면 이전 화면으로 돌아갈 때 사용하는 버튼을 길게 눌러 시작 화면을 벗길 수도 있습니다.",  // Korean
         u"若啟用此設定，也可持續按住用於返回的按鈕來撕下開始畫面。",  // Chinese (traditional)
         u"若启用此设定，也可持续按住用于返回的按键来撕下开始画面。",  // Chinese (simplified)
         u"Jos otat tämän asetuksen käyttöön, voit pyyhkäistä käynnistysnäyttöä myös pitämällä paluunäppäintä painettuna.",  // Finnish
         u"Om du aktiverar det här alternativet kan du även dra bort startskärmen genom att hålla ned knappen som används för att gå tillbaka.",  // Swedish
         u"Hvis du aktiverer denne indstilling, kan du også trække startskærmen ved at holde den knap nede, der bruges til at gå tilbage.",  // Danish
         u"Hvis du slår på denne innstillingen, kan du også bla startskjermen ved å holde nede knappen som brukes til å gå tilbake.",  // Norwegian
         u"Po włączeniu tego ustawienia ekran początkowy można też zdjąć, naciskając i przytrzymując przycisk używany do cofania.",  // Polish
         u"Se você ativar essa configuração, também poderá levantar a tela inicial mantendo pressionado o botão usado para voltar.",  // Portuguese (Brazil)
         u"If you turn this setting on, you can also peel the start screen by pressing and holding the button used to go back.",  // English (United Kingdom)
         u"Bu seçeneği açık olarak ayarlarsanız, geri dönmek için kullanılan düğmeyi basılı tutarak da başlangıç ekranını soyabilirsiniz.",  // Turkish
     }},
};
#undef SAME

const unsigned kWordsNum = sizeof(kWords) / sizeof(kWords[0]);
