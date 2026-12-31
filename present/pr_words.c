#include "pr_words.h"

#include "pr_lang.h"
#include "pr_texts.h"

#include <stdio.h>
#include <string.h>

/* English; then in the order of pr_lang.h:
   zh | zht | fr | de | it | pl | pt | ru | es | esl | ja | ko | sv | th | tr | ar.
   tools/convert/langfont.py reads this file for the characters it needs. */
static const char *const WORDS[][2] = {
    { "Loadout", "装备|裝備|Équipement|Ausrüstung|Dotazione|Wyposażenie|Equipamento|Снаряжение|Equipamiento|Equipamiento|装備|장비|Utrustning|อุปกรณ์|Donanım|العتاد" },
    /* the options */
    { "Screen Shake", "屏幕震动|螢幕震動|Secousses de l'écran|Bildschirmwackeln|Vibrazione dello schermo|Drgania ekranu|Tremor da tela|Тряска экрана|"
                      "Temblor de pantalla|Vibración de pantalla|画面の揺れ|화면 흔들림|Skärmskakning|การสั่นของหน้าจอ|Ekran sarsıntısı|اهتزاز الشاشة" },
    { "The board shakes on heavy hits.",
      "受到重击时棋盘会震动。|受到重擊時棋盤會震動。|Le plateau tremble lors des gros impacts.|Das Spielfeld wackelt bei schweren Treffern.|Il campo trema con i colpi pesanti.|"
      "Plansza drży przy silnych trafieniach.|O tabuleiro treme com golpes fortes.|Поле трясётся при сильных ударах.|El tablero tiembla con los golpes fuertes.|"
      "El tablero tiembla con los golpes fuertes.|強い攻撃で盤面が揺れます。|강한 공격에 보드가 흔들립니다.|Spelplanen skakar vid hårda träffar.|"
      "กระดานจะสั่นเมื่อถูกโจมตีอย่างหนัก|Ağır darbelerde tahta sarsılır.|تهتز اللوحة عند الضربات القوية." },
    { "Weather", "天气|天氣|Météo|Wetter|Meteo|Pogoda|Clima|Погода|Clima|Clima|天候|날씨|Väder|สภาพอากาศ|Hava durumu|الطقس" },
    { "Rain and snow in some battles. Uses more power.",
      "部分战斗中会下雨或下雪。更耗电。|部分戰鬥中會下雨或下雪。更耗電。|Pluie et neige dans certains combats. Consomme plus d'énergie.|Regen und Schnee in manchen Kämpfen. Verbraucht mehr Strom.|"
      "Pioggia e neve in alcune battaglie. Consuma più batteria.|Deszcz i śnieg w niektórych bitwach. Zużywa więcej energii.|Chuva e neve em algumas batalhas. Gasta mais bateria.|"
      "Дождь и снег в некоторых боях. Расходует больше заряда.|Lluvia y nieve en algunas batallas. Gasta más batería.|Lluvia y nieve en algunas batallas. Gasta más batería.|"
      "一部の戦闘で雨や雪が降ります。電池の消費が増えます。|일부 전투에서 비나 눈이 내립니다. 전력을 더 사용합니다.|Regn och snö i vissa strider. Drar mer ström.|"
      "มีฝนและหิมะในบางการต่อสู้ ใช้พลังงานมากขึ้น|Bazı savaşlarda yağmur ve kar. Daha fazla güç harcar.|مطر وثلج في بعض المعارك. يستهلك طاقة أكثر." },
    { "Battery", "电池|電池|Batterie|Akku|Batteria|Bateria|Bateria|Батарея|Batería|Batería|バッテリー|배터리|Batteri|แบตเตอรี่|Pil|البطارية" },
    { "The charge beside the power bar.",
      "在电网条旁显示电量。|在電網條旁顯示電量。|La charge à côté de la barre d'énergie.|Der Ladestand neben der Energieleiste.|La carica accanto alla barra dell'energia.|Poziom naładowania obok paska energii.|"
      "A carga ao lado da barra de energia.|Заряд рядом со шкалой энергии.|La carga junto a la barra de energía.|La carga junto a la barra de energía.|電力バーの横に残量を表示します。|"
      "전력 막대 옆에 잔량을 표시합니다.|Laddningen bredvid energimätaren.|แสดงประจุข้างแถบพลังงาน|Güç çubuğunun yanındaki şarj.|الشحن بجانب شريط الطاقة." },
    { "Dim Screen", "屏幕变暗|螢幕變暗|Assombrir l'écran|Bildschirm abdunkeln|Oscura schermo|Przyciemnij ekran|Escurecer tela|Затемнять экран|Atenuar pantalla|Atenuar pantalla|"
                    "画面を暗くする|화면 어둡게|Dämpa skärmen|หรี่หน้าจอ|Ekranı karart|تعتيم الشاشة" },
    { "The screen gets darker after 60 seconds without a button. Saves power.",
      "60 秒无按键后屏幕变暗。省电。|60 秒無按鍵後螢幕變暗。省電。|L'écran s'assombrit après 60 secondes sans bouton. Économise la batterie.|Der Bildschirm wird nach 60 Sekunden ohne Taste dunkler. Spart Strom.|"
      "Lo schermo si oscura dopo 60 secondi senza tasti. Risparmia batteria.|Ekran ciemnieje po 60 sekundach bez przycisku. Oszczędza energię.|A tela escurece após 60 segundos sem botões. Economiza bateria.|"
      "Экран темнеет через 60 секунд без нажатий. Экономит заряд.|La pantalla se oscurece tras 60 segundos sin botones. Ahorra batería.|La pantalla se oscurece tras 60 segundos sin botones. Ahorra batería.|"
      "60秒間ボタンを押さないと画面が暗くなります。電池を節約します。|60초 동안 버튼을 누르지 않으면 화면이 어두워집니다. 전력을 아낍니다.|Skärmen blir mörkare efter 60 sekunder utan knapptryck. Sparar ström.|"
      "หน้าจอจะมืดลงเมื่อไม่กดปุ่ม 60 วินาที ประหยัดพลังงาน|60 saniye tuşa basılmazsa ekran kararır. Güç tasarrufu sağlar.|تصبح الشاشة أغمق بعد 60 ثانية دون أزرار. يوفر الطاقة." },
    { "Button Layout", "按键布局|按鍵配置|Commandes|Tastenbelegung|Disposizione tasti|Układ przycisków|Layout dos botões|Раскладка кнопок|Distribución de botones|Distribución de botones|"
                       "ボタン配置|버튼 배치|Knapplayout|รูปแบบปุ่ม|Tuş düzeni|تخطيط الأزرار" },
    { "The buttons in a battle.",
      "战斗中的按键。|戰鬥中的按鍵。|Les boutons en combat.|Die Tasten im Kampf.|I tasti in battaglia.|Przyciski podczas bitwy.|"
      "Os botões em batalha.|Кнопки в бою.|Los botones en batalla.|Los botones en batalla.|戦闘中のボタン。|전투 중의 버튼.|"
      "Knapparna i strid.|ปุ่มในการต่อสู้|Savaştaki tuşlar.|الأزرار في المعركة." },
    /* the button layout page */
    { "Tap: next mech", "短按：下一个机甲|短按：下一個機甲|Appui : mecha suivant|Tippen: nächster Mech|Tocca: mech successivo|Naciśnij: następny mech|Toque: próxima meka|Нажать: следующий мех|"
                        "Pulsar: siguiente mech|Pulsar: siguiente mech|押す：次のメカ|누르기: 다음 메크|Tryck: nästa mecha|แตะ: จักรกลถัดไป|Bas: sonraki meka|ضغطة: الآلي التالي" },
    { "Hold: info", "长按：信息|長按：資訊|Maintenir : infos|Halten: Info|Tieni premuto: info|Przytrzymaj: informacje|Segurar: informações|Удерживать: сведения|Mantener: información|"
                    "Mantener: información|長押し：情報|길게: 정보|Håll: info|ค้าง: ข้อมูล|Basılı tut: bilgi|مطولا: معلومات" },
    { "Move the cursor", "移动光标|移動游標|Déplacer le curseur|Cursor bewegen|Muovi il cursore|Ruch kursora|Mover o cursor|Перемещение курсора|Mover el cursor|Mover el cursor|"
                         "カーソル移動|커서 이동|Flytta markören|เลื่อนเคอร์เซอร์|İmleci hareket ettir|تحريك المؤشر" },
    { "Tap: weapon 1", "短按：武器1|短按：武器1|Appui : arme 1|Tippen: Waffe 1|Tocca: arma 1|Naciśnij: broń 1|Toque: arma 1|Нажать: оружие 1|Pulsar: arma 1|Pulsar: arma 1|"
                       "押す：ウエポン1|누르기: 무기 1|Tryck: vapen 1|แตะ: อาวุธ 1|Bas: silah 1|ضغطة: السلاح 1" },
    { "Hold: objectives", "长按：目标|長按：目標|Maintenir : objectifs|Halten: Ziele|Tieni premuto: obiettivi|Przytrzymaj: cele|Segurar: objetivos|Удерживать: задачи|Mantener: objetivos|"
                          "Mantener: objetivos|長押し：目標|길게: 목표|Håll: mål|ค้าง: เป้าหมาย|Basılı tut: hedefler|مطولا: الأهداف" },
    { "End turn (twice)", "结束回合（两次）|結束回合（兩次）|Fin du tour (2 fois)|Runde beenden (2x)|Fine turno (2 volte)|Koniec tury (2 razy)|Fim do turno (2 vezes)|Конец хода (дважды)|"
                          "Fin del turno (2 veces)|Fin del turno (2 veces)|ターン終了（2回）|턴 종료 (두 번)|Avsluta omgång (2 gånger)|จบเทิร์น (สองครั้ง)|Turu bitir (iki kez)|إنهاء الدور (مرتين)" },
    { "Select, move, fire", "选择、移动、开火|選擇、移動、開火|Choisir, bouger, tirer|Wählen, ziehen, feuern|Scegli, muovi, spara|Wybór, ruch, strzał|Escolher, mover, atirar|Выбор, ход, огонь|"
                            "Elegir, mover, disparar|Elegir, mover, disparar|選択、移動、発射|선택, 이동, 발사|Välj, flytta, skjut|เลือก ย้าย ยิง|Seç, hareket et, ateş et|اختيار، تحريك، إطلاق" },
    { "Cancel, back", "取消、返回|取消、返回|Annuler, retour|Abbrechen, zurück|Annulla, indietro|Anuluj, wróć|Cancelar, voltar|Отмена, назад|Cancelar, volver|Cancelar, volver|"
                      "取消、戻る|취소, 뒤로|Avbryt, tillbaka|ยกเลิก ย้อนกลับ|İptal, geri|إلغاء، رجوع" },
    { "Tap: reset turn", "短按：重置回合|短按：重置回合|Appui : réinitialiser|Tippen: Runde zurücksetzen|Tocca: reset turno|Naciśnij: zresetuj turę|Toque: reiniciar turno|"
                         "Нажать: сброс хода|Pulsar: reiniciar turno|Pulsar: reiniciar turno|押す：ターンをリセット|누르기: 턴 초기화|Tryck: återställ omgång|แตะ: รีเซ็ตเทิร์น|Bas: turu sıfırla|ضغطة: إعادة الدور" },
    { "Hold: unit order", "长按：单位顺序|長按：單位順序|Maintenir : ordre des unités|Halten: Reihenfolge|Tieni premuto: ordine unità|Przytrzymaj: kolejność|Segurar: ordem das unidades|"
                          "Удерживать: порядок|Mantener: orden|Mantener: orden|長押し：行動順|길게: 유닛 순서|Håll: turordning|ค้าง: ลำดับยูนิต|Basılı tut: birim sırası|مطولا: ترتيب الوحدات" },
    { "Pause menu", "暂停菜单|暫停選單|Menu pause|Pausenmenü|Menu di pausa|Menu pauzy|Menu de pausa|Меню паузы|Menú de pausa|Menú de pausa|ポーズメニュー|일시 정지 메뉴|Pausmeny|เมนูหยุดชั่วคราว|Duraklatma menüsü|قائمة الإيقاف" },
    /* the profiles */
    { "Profiles", "配置文件|個人檔案|Profils|Profile|Profili|Profile|Perfis|Профили|Perfiles|Perfiles|プロフィール|프로필|Profiler|โปรไฟล์|Profiller|الملفات" },
    { "In use", "使用中|使用中|Utilisé|In Benutzung|In uso|W użyciu|Em uso|Используется|En uso|En uso|使用中|사용 중|Används|กำลังใช้|Kullanımda|قيد الاستخدام" },
    { "Campaign in progress", "战役进行中|戰役進行中|Campagne en cours|Laufende Kampagne|Campagna in corso|Kampania w toku|Campanha em andamento|Кампания начата|Campaña en curso|"
                              "Campaña en curso|キャンペーン進行中|캠페인 진행 중|Pågående kampanj|กำลังเล่นแคมเปญ|Sefer sürüyor|حملة جارية" },
    { "No campaign", "没有战役|沒有戰役|Pas de campagne|Keine Kampagne|Nessuna campagna|Brak kampanii|Sem campanha|Нет кампании|Sin campaña|Sin campaña|キャンペーンなし|캠페인 없음|"
                     "Ingen kampanj|ไม่มีแคมเปญ|Sefer yok|لا توجد حملة" },
    { "Campaign", "战役|戰役|Campagne|Kampagne|Campagna|Kampania|Campanha|Кампания|Campaña|Campaña|キャンペーン|캠페인|Kampanj|แคมเปญ|Sefer|الحملة" },
    { "In progress", "进行中|進行中|En cours|Läuft|In corso|W toku|Em andamento|Начата|En curso|En curso|進行中|진행 중|Pågår|กำลังเล่น|Sürüyor|جارية" },
    { "Games won", "获胜次数|獲勝次數|Victoires|Siege|Vittorie|Wygrane|Vitórias|Победы|Victorias|Victorias|勝利数|승리 횟수|Vinster|ชนะ|Zaferler|الانتصارات" },
    { "Islands secured", "已保卫岛屿|已保衛島嶼|Îles sécurisées|Gesicherte Inseln|Isole protette|Zabezpieczone wyspy|Ilhas protegidas|Защищено островов|Islas aseguradas|Islas aseguradas|"
                         "確保したアイランド|확보한 섬|Säkrade öar|เกาะที่ปลอดภัย|Korunan adalar|الجزر المؤمنة" },
    { "Vek killed", "消灭的Vek|消滅的Vek|Veks tués|Getötete Vek|Vek uccisi|Zabite veki|Veks mortos|Убито веков|Veks eliminados|Veks eliminados|倒したVek|처치한 Vek|Dödade vek|"
                    "Vek ที่ถูกฆ่า|Öldürülen Vek|Vek المقتولون" },
    { "Pilots unlocked", "已解锁机师|已解鎖駕駛員|Pilotes débloqués|Freigeschaltete Piloten|Piloti sbloccati|Odblokowani piloci|Pilotos liberados|Открыто пилотов|Pilotos desbloqueados|"
                         "Pilotos desbloqueados|解放したパイロット|해금한 파일럿|Upplåsta piloter|นักบินที่ปลดล็อก|Açılan pilotlar|الربابنة المفتوحون" },
    { "Its own campaign, pilots,", "拥有独立的战役、机师、|擁有獨立的戰役、駕駛員、|Sa campagne, ses pilotes,|Eigene Kampagne, Piloten,|Campagna, piloti, squadre|Własna kampania, piloci,|"
                                   "Campanha, pilotos, esquadrões|Своя кампания, пилоты,|Su propia campaña, pilotos,|Su propia campaña, pilotos,|キャンペーン、パイロット、|자체 캠페인, 파일럿,|"
                                   "Egen kampanj, piloter,|มีแคมเปญ นักบิน|Kendi seferi, pilotları,|حملة وربابنة وفرق" },
    { "squads and achievements.", "战队和成就。|小隊和成就。|escadrons et succès.|Einheiten und Erfolge.|e obiettivi separati.|oddziały i osiągnięcia.|e conquistas próprios.|отряды и достижения.|"
                                  "escuadrones y logros.|escuadrones y logros.|部隊、実績は別々です。|분대와 도전과제이 있습니다.|grupper och prestationer.|ทีม และความสำเร็จของตัวเอง|takımları ve başarımları.|وإنجازات خاصة به." },
    { "The options are shared.", "选项是共用的。|選項是共用的。|Les options sont communes.|Die Optionen gelten für alle.|Le opzioni sono in comune.|Opcje są wspólne.|As opções são comuns.|"
                                 "Параметры общие.|Las opciones son comunes.|Las opciones son comunes.|オプションは共通です。|옵션은 공유됩니다.|Alternativen delas.|ใช้ตัวเลือกร่วมกัน|Seçenekler ortaktır.|الخيارات مشتركة." },
    { "Name", "名称|名稱|Nom|Name|Nome|Nazwa|Nome|Имя|Nombre|Nombre|名前|이름|Namn|ชื่อ|Ad|الاسم" },
    { "Letter", "输入|輸入|Lettre|Buchstabe|Lettera|Litera|Letra|Буква|Letra|Letra|文字|글자|Bokstav|ตัวอักษร|Harf|حرف" },
    { "Erase", "删除|刪除|Effacer|Löschen|Cancella|Usuń|Apagar|Стереть|Borrar|Borrar|消す|지우기|Sudda|ลบ|Sil|مسح" },
    { "Done", "完成|完成|Terminé|Fertig|Fatto|Gotowe|Pronto|Готово|Listo|Listo|完了|완료|Klar|เสร็จ|Tamam|تم" },
    { "Use", "使用|使用|Utiliser|Verwenden|Usa|Użyj|Usar|Выбрать|Usar|Usar|使う|사용|Använd|ใช้|Kullan|استخدام" },
    { "Delete $1?", "删除 $1？|刪除 $1？|Supprimer $1 ?|$1 löschen?|Eliminare $1?|Usunąć $1?|Excluir $1?|Удалить $1?|¿Eliminar $1?|¿Eliminar $1?|$1を削除しますか？|$1 삭제?|"
                    "Ta bort $1?|ลบ $1?|$1 silinsin mi?|حذف $1؟" },
    { "Its campaign, pilots and achievements will be lost.",
      "其战役、机师和成就将会丢失。|其戰役、駕駛員和成就將會遺失。|Sa campagne, ses pilotes et ses succès seront perdus.|Kampagne, Piloten und Erfolge gehen verloren.|Campagna, piloti e obiettivi andranno persi.|"
      "Kampania, piloci i osiągnięcia zostaną utracone.|A campanha, os pilotos e as conquistas serão perdidos.|Кампания, пилоты и достижения будут потеряны.|Se perderán su campaña, pilotos y logros.|"
      "Se perderán su campaña, pilotos y logros.|キャンペーン、パイロット、実績は失われます。|캠페인, 파일럿, 도전과제이 사라집니다.|Kampanj, piloter och prestationer går förlorade.|"
      "แคมเปญ นักบิน และความสำเร็จจะหายไป|Seferi, pilotları ve başarımları silinecek.|ستفقد حملته وربابنته وإنجازاته." },
    { "The game goes on with $1.", "游戏将以 $1 继续。|遊戲將以 $1 繼續。|La partie continue avec $1.|Das Spiel geht mit $1 weiter.|Il gioco continua con $1.|Gra toczy się dalej z $1.|"
                                   "O jogo continua com $1.|Игра продолжится с $1.|El juego continúa con $1.|El juego continúa con $1.|$1で続けます。|$1(으)로 계속합니다.|Spelet fortsätter med $1.|"
                                   "เกมจะดำเนินต่อด้วย $1|Oyun $1 ile sürer.|تستمر اللعبة مع $1." },
    { "A new, empty profile takes its place.", "一个新的空配置文件将取代它。|一個新的空個人檔案將取代它。|Un nouveau profil vide le remplace.|Ein neues, leeres Profil ersetzt es.|Un nuovo profilo vuoto lo sostituisce.|"
                                               "Zastąpi go nowy, pusty profil.|Um novo perfil vazio toma o lugar.|Его заменит новый пустой профиль.|Un perfil nuevo y vacío lo sustituye.|"
                                               "Un perfil nuevo y vacío lo reemplaza.|新しい空のプロフィールに替わります。|새 빈 프로필로 대체됩니다.|En ny, tom profil tar dess plats.|โปรไฟล์ใหม่ที่ว่างเปล่าจะมาแทนที่|"
                                               "Yerine yeni, boş bir profil gelir.|يحل محله ملف جديد فارغ." },
    /* campaign and battle */
    { "SAVING...", "保存中...|儲存中...|SAUVEGARDE...|SPEICHERN...|SALVATAGGIO...|ZAPISYWANIE...|SALVANDO...|СОХРАНЕНИЕ...|GUARDANDO...|GUARDANDO...|セーブ中...|저장 중...|SPARAR...|"
                   "กำลังบันทึก...|KAYDEDİLİYOR...|جار الحفظ..." },
    { "EMPTY", "空|空|VIDE|LEER|VUOTO|PUSTE|VAZIO|ПУСТО|VACÍO|VACÍO|なし|비어 있음|TOM|ว่าง|BOŞ|فارغ" },
    { "NEW", "新|新|NOUVEAU|NEU|NUOVO|NOWY|NOVO|НОВЫЙ|NUEVO|NUEVO|NEW|NEW|NY|ใหม่|YENİ|جديد" },
    { "New pilot: take to unlock in the hangar.",
      "新机师：选取后可在机库中解锁。|新駕駛員：選取後可在機庫中解鎖。|Nouveau pilote : prenez-le pour le débloquer au hangar.|Neuer Pilot: nehmen, um ihn im Hangar freizuschalten.|"
      "Nuovo pilota: prendilo per sbloccarlo nell'hangar.|Nowy pilot: weź, aby odblokować w hangarze.|Novo piloto: pegue para liberar no hangar.|Новый пилот: возьмите, чтобы открыть его в ангаре.|"
      "Piloto nuevo: tómalo para desbloquearlo en el hangar.|Piloto nuevo: tómalo para desbloquearlo en el hangar.|新パイロット：選ぶと格納庫で解放されます。|새 파일럿: 선택하면 격납고에서 해금됩니다.|"
      "Ny pilot: ta för att låsa upp i hangaren.|นักบินใหม่: รับเพื่อปลดล็อกในโรงเก็บ|Yeni pilot: hangarda açmak için al.|ربان جديد: خذه لفتحه في الحظيرة." },
    { "Unlock this squad for $1 coins?",
      "花费 $1 枚硬币解锁此战队？|花費 $1 枚硬幣解鎖此小隊？|Débloquer cet escadron pour $1 pièces ?|Diese Einheit für $1 Münzen freischalten?|Sbloccare questa squadra per $1 monete?|"
      "Odblokować ten oddział za $1 monet?|Liberar este esquadrão por $1 moedas?|Открыть этот отряд за $1 монет?|¿Desbloquear este escuadrón por $1 monedas?|¿Desbloquear este escuadrón por $1 monedas?|"
      "コイン$1枚でこの部隊を解放しますか？|코인 $1개로 이 분대를 해금할까요?|Lås upp gruppen för $1 mynt?|ปลดล็อกทีมนี้ด้วย $1 เหรียญ?|Bu takım $1 jetonla açılsın mı?|فتح هذه الفرقة مقابل $1 عملات؟" },
    { "Next Mech", "下一个机甲|下一個機甲|Mecha suivant|Nächster Mech|Mech successivo|Następny mech|Próxima meka|Следующий мех|Siguiente mech|Siguiente mech|次のメカ|다음 메크|Nästa mecha|จักรกลถัดไป|Sonraki meka|الآلي التالي" },
    { "Take Back", "收回|收回|Reprendre|Zurücknehmen|Riprendi|Cofnij|Recolher|Вернуть|Retirar|Retirar|戻す|되돌리기|Ta tillbaka|นำกลับ|Geri al|استرجاع" },
    { "Units", "单位|單位|Unités|Einheiten|Unità|Jednostki|Unidades|Юниты|Unidades|Unidades|ユニット|유닛|Enheter|ยูนิต|Birimler|الوحدات" },
    { "Weapon Info", "武器信息|武器資訊|Infos arme|Waffeninfo|Info arma|Info o broni|Info da arma|Об оружии|Info del arma|Info del arma|ウエポン情報|무기 정보|Vapeninfo|ข้อมูลอาวุธ|Silah bilgisi|معلومات السلاح" },
    { "Weapon", "武器|武器|Arme|Waffe|Arma|Broń|Arma|Оружие|Arma|Arma|ウエポン|무기|Vapen|อาวุธ|Silah|السلاح" },
    { "(no squad)", "（无战队）|（無小隊）|(pas d'escadron)|(keine Einheit)|(nessuna squadra)|(brak oddziału)|(sem esquadrão)|(нет отряда)|(sin escuadrón)|(sin escuadrón)|（部隊なし）|(분대 없음)|"
                    "(ingen grupp)|(ไม่มีทีม)|(takım yok)|(لا توجد فرقة)" },
    { "Upgrade", "升级|升級|Amélioration|Upgrade|Potenziamento|Ulepszenie|Melhoria|Улучшение|Mejora|Mejora|アップグレード|업그레이드|Uppgradering|อัปเกรด|Yükseltme|ترقية" },
    { "Power the weapon first", "请先给武器供能|請先給武器供能|Alimentez d'abord l'arme|Zuerst die Waffe mit Energie versorgen|Alimenta prima l'arma|Najpierw zasil broń|Energize a arma primeiro|"
                                "Сначала подайте энергию на оружие|Primero da energía al arma|Primero da energía al arma|先にウエポンへ電力を|먼저 무기에 전력을 공급하세요|Ge vapnet ström först|จ่ายพลังงานให้อาวุธก่อน|"
                                "Önce silaha güç ver|زود السلاح بالطاقة أولا" },
    { "Not in this version yet.", "此版本尚未提供。|此版本尚未提供。|Pas encore dans cette version.|Noch nicht in dieser Version.|Non ancora in questa versione.|Jeszcze nie w tej wersji.|"
                                  "Ainda não nesta versão.|Пока нет в этой версии.|Aún no está en esta versión.|Aún no está en esta versión.|このバージョンにはまだありません。|이 버전에는 아직 없습니다.|"
                                  "Finns inte i den här versionen än.|ยังไม่มีในเวอร์ชันนี้|Bu sürümde henüz yok.|غير متوفر في هذا الإصدار بعد." },
    /* why a button did nothing (pr_play.c) */
    { "CANNOT MOVE", "无法移动|無法移動|MOUVEMENT IMPOSSIBLE|BEWEGUNG NICHT MÖGLICH|NON PUÒ MUOVERSI|RUCH NIEMOŻLIWY|NÃO PODE MOVER|НЕ МОЖЕТ ДВИГАТЬСЯ|NO SE PUEDE MOVER|NO SE PUEDE MOVER|"
                     "移動できません|이동할 수 없음|KAN INTE FLYTTAS|เคลื่อนที่ไม่ได้|HAREKET EDEMEZ|لا يمكن التحرك" },
    { "NO USES LEFT", "已用完|已用完|PLUS D'UTILISATIONS|AUFGEBRAUCHT|USI ESAURITI|BRAK UŻYĆ|SEM USOS|ИСЧЕРПАНО|SIN USOS|SIN USOS|使用回数なし|사용 횟수 없음|INGA ANVÄNDNINGAR KVAR|ใช้หมดแล้ว|"
                      "KULLANIM KALMADI|نفدت الاستخدامات" },
    { "NO TARGETS", "没有目标|沒有目標|AUCUNE CIBLE|KEINE ZIELE|NESSUN BERSAGLIO|BRAK CELÓW|SEM ALVOS|НЕТ ЦЕЛЕЙ|SIN OBJETIVOS|SIN OBJETIVOS|目標なし|대상 없음|INGA MÅL|ไม่มีเป้าหมาย|HEDEF YOK|لا أهداف" },
    { "NO WEAPON", "没有武器|沒有武器|PAS D'ARME|KEINE WAFFE|NESSUNA ARMA|BRAK BRONI|SEM ARMA|НЕТ ОРУЖИЯ|SIN ARMA|SIN ARMA|ウエポンなし|무기 없음|INGET VAPEN|ไม่มีอาวุธ|SİLAH YOK|لا سلاح" },
    { "NO REPAIR", "无法修理|無法修理|PAS DE RÉPARATION|KEINE REPARATUR|NESSUNA RIPARAZIONE|BRAK NAPRAWY|SEM REPARO|РЕМОНТ НЕВОЗМОЖЕН|SIN REPARACIÓN|SIN REPARACIÓN|修理できません|수리 불가|INGEN REPARATION|"
                   "ซ่อมไม่ได้|ONARIM YOK|لا إصلاح" },
    { "NOTHING TO RESET", "没有可重置的内容|沒有可重置的內容|RIEN À RÉINITIALISER|NICHTS ZURÜCKZUSETZEN|NIENTE DA RESETTARE|NIE MA CZEGO RESETOWAĆ|NADA A REINICIAR|НЕЧЕГО СБРАСЫВАТЬ|NADA QUE REINICIAR|"
                          "NADA QUE REINICIAR|リセットするものがありません|초기화할 것이 없음|INGET ATT ÅTERSTÄLLA|ไม่มีอะไรให้รีเซ็ต|SIFIRLANACAK BİR ŞEY YOK|لا شيء لإعادته" },
};

/* our fixed English words that are texts of the game */
static const char *const WORDS_ID[][2] = {
    { "CONTROLS", "Controls_Title" }, { "Undo move", "Gamepad_Undo_Move" }, { "Save and quit", "Button_Escape_Quit" }, { "Weapon 1", "Weapon1_Title" },
    { "Weapon 2", "Weapon2_Title" }, { "Repair", "Repair_Title" }, { "BACK", "Gamepad_Back" }, { "Back", "Gamepad_Back" }, { "NOT POWERED", "Upgrade_NotPowered" },
    { "RESET USED", "Button_UndoTurnUsed" }, { "NO PILOT", "Research_No_Pilot" }, { "No Pilot", "Research_No_Pilot" }, { "Health:", "TipTitle_HangarHealth" }, { "Move:", "Upgrade_Move" },
    { "Island Locked", "Island_UnlockTitle" }, { "Corporate HQ", "Default_Region_Name" }, { "Victories", "Ach_General_1" }, { "Metagame", "Ach_General_2" },
    { "Island Challenges", "Ach_General_3" }, { "Pilot Challenges", "Ach_General_4" }, { "Challenge Runs", "Ach_General_5" },
    { "Squad Achievements", "Game_Menu_Squad_Achievements_Title" }, { "Island Progress", "Game_Menu_Island_Progress_Title" },
    { "Timeline Playtime", "Game_Menu_Timeline_Playtime_Title" }, { "Difficulty", "Game_Menu_Difficulty_Title" }, { "Confirm", "Gamepad_Confirm" }, { "Close", "Gamepad_Close" },
    { "Achievements", "Button_MainAchievs" }, { "None", "Pilot_None" }, { "No score", "StatScreen_No_Score" }, { "Saved: $1", "Stats_Saved" }, { "New Profile", "New_Profile_Title" },
    { "Cancel", "Gamepad_Cancel" }, { "Create", "Gamepad_Create" }, { "Rename", "Gamepad_Rename" }, { "Delete", "Gamepad_Delete" }, { "Info", "Gamepad_Info" }, { "Mech", "Gamepad_Mech" },
    { "Examine", "Gamepad_Examine" }, { "Examine Top Scores", "Gamepad_Top_Scores" }, { "Select", "Gamepad_Select" }, { "Toggle", "Gamepad_Toggle" }, { "Start", "Button_Hangar_Start" },
    { "Locked.", "Hangar_Locked" }, { "GRID", "Top_Grid" }, { "POWER", "Top_Power" }, { "DEFENSE", "Top_Defense" }, { "Difficulty ", "Game_Menu_Difficulty_Title" },
    { "A.I. Unit", "Pilot_Artificial_Name" }, { "(Failed)", "Mission_Obj_Failed" }, { "Continue", "Button_Continue" }, { "Grants Reputation.", "SellPilot_Confirm" },
    { "Easy", "Toggle_Easy" }, { "Normal", "Toggle_Normal" }, { "Hard", "Toggle_Hard" }, { "Unfair", "Toggle_Unfair" }, { "Random Squad", "Hangar_Randomized" },
    { "Custom Squad", "Hangar_Customized" }, { "Island Unlocked!", "Island_UnlockedTitle" }, { "Change Squad", "Gamepad_Change_Squad" }, { "Change Time Traveler", "Button_Hangar_Pilot" },
    { "Weapon Available", "Weapon_Available" }, { "Yes", "Gamepad_Yes" }, { "No", "Gamepad_No" },
};
#define COUNT(a) (sizeof(a) / sizeof(a)[0])

const char *pr_word(const char *en)
{
    static char text[COUNT(WORDS)][400];
    static int have = -1;
    int lang = pr_lang_now();
    if (lang == PR_LANG_EN || !en[0])
        return en;
    if (have != lang) {
        for (size_t i = 0; i < COUNT(WORDS); i++) {
            const char *p = WORDS[i][1];
            for (int k = 1; k < lang && p; k++)
                p = (p = strchr(p, '|')) ? p + 1 : NULL;
            snprintf(text[i], sizeof text[i], "%.*s", p ? (int)strcspn(p, "|") : 0, p ? p : "");
        }
        have = lang;
    }
    for (size_t i = 0; i < COUNT(WORDS); i++)
        if (strcmp(WORDS[i][0], en) == 0)
            return text[i][0] ? text[i] : en;
    for (size_t i = 0; i < COUNT(WORDS_ID); i++)
        if (strcmp(WORDS_ID[i][0], en) == 0) {
            const char *t = pr_texts_get(WORDS_ID[i][1]);
            return t && t[0] ? t : en;
        }
    return en;
}

const char *pr_text_or(const char *id, const char *en)
{
    const char *t = pr_texts_get(id);
    return t && t[0] ? t : en;
}

const char *pr_class_word(const char *cls)
{
    char id[80];
    snprintf(id, sizeof id, "Skill_Class%s", cls);
    const char *t = cls[0] ? pr_texts_get(id) : NULL;
    return t ? t : cls;
}

void pr_word_arg(char *out, size_t cap, const char *en, const char *arg)
{
    const char *t = pr_word(en), *d = strstr(t, "$1");
    snprintf(out, cap, "%.*s%s%s", d ? (int)(d - t) : (int)strlen(t), t, d ? arg : "", d ? d + 2 : "");
}

void pr_time_text(char *out, size_t cap, long h, long m, long s)
{
    static const char *const U[PR_LANGS][3] = {
        [PR_LANG_ZH] = { "时", "分", "秒" }, [PR_LANG_ZHT] = { "時", "分", "秒" }, [PR_LANG_KO] = { "시간", "분", "초" }, [PR_LANG_TH] = { "ชม.", "น.", "วิ." },
        [PR_LANG_AR] = { "س", "د", "ث" }, [PR_LANG_SV] = { "t", "m", "s" }, [PR_LANG_DE] = { " St.", " Min.", " Sek." }, [PR_LANG_JA] = { "時", "分", "秒" },
        [PR_LANG_RU] = { "ч", "м", "с" }, [PR_LANG_PL] = { "g", "m", "s" }, [PR_LANG_TR] = { "s", "d", "s" } };
    const char *const *u = U[pr_lang_now()];
    snprintf(out, cap, "%ld%s %02ld%s %02ld%s", h, u[0] ? u[0] : "h", m, u[1] ? u[1] : "m", s, u[2] ? u[2] : "s");
}
