#ifdef HARMONY_EXTERNAL_TEXT
#include "remote_fb.h"
#endif
#include "remote_i18n.h"
#include <string.h>

remote_lang_t g_language = REMOTE_LANG_EN;

static const char * const g_remote_strings[STR_COUNT][REMOTE_LANG_COUNT] = {
    /* STR_ACTIVITIES */
    { "Activities", "Aktivitäten", "Activites", "Activiteiten", "Actividades", "Attività", "פעילויות" },
    /* STR_DEVICES */
    { "Devices", "Geräte", "Appareils", "Apparaten", "Dispositivos", "Dispositivi", "מכשירים" },
    /* STR_COMMANDS */
    { "Commands", "Befehle", "Commandes", "Opdrachten", "Comandos", "Comandi", "פקודות" },
    /* STR_SETTINGS */
    { "Settings", "Einstellungen", "Parametres", "Instellingen", "Ajustes", "Impostazioni", "הגדרות" },
    /* STR_RF_PAIRING */
    { "RF PAIRING", "RF KOPPLUNG", "PAIRAGE RF", "RF KOPPELING", "VINCULAR RF", "ABBINA RF", "צימוד אלחוטי" },
    /* STR_NOT_PAIRED */
    { "NOT PAIRED", "NICHT GEKOPPELT", "NON PAIRE", "NIET GEKOPPELD", "NO VINCULADO", "NON ABBINATO", "לא מצומד" },
    /* STR_NO_HUB */
    { "No Hub", "Kein Hub", "Sans Hub", "Geen Hub", "Sin Hub", "No Hub", "אין רכזת" },
    /* STR_TAB_ACT */
    { "ACT", "AKT", "ACT", "ACT", "ACT", "ATT", "פעילות" },
    /* STR_TAB_CMD */
    { "CMD", "BEF", "CMD", "OPD", "CMD", "CMD", "פקודות" },
    /* STR_TAB_DEV */
    { "DEV", "GER", "DIS", "APP", "DIS", "DIS", "מכשיר" },

    /* STR_NO_ACTIVITIES */
    { "No activities", "Keine Aktivitäten", "Aucune activite", "Geen activiteiten", "Sin actividades", "Nessuna attività", "אין פעילויות" },
    /* STR_SYNCING_WITH_HUB */
    { "Syncing with Hub...", "Synchronisiere...", "Sync avec le Hub...", "Synchroniseren...", "Sincronizando...", "Sincronizzazione...", "מסנכרן עם הרכזת..." },
    /* STR_TAP_AGAIN_TO_CONFIRM: a switch or power off armed by a tap */
    { "Tap again to confirm", "Erneut tippen", "Touchez encore", "Tik nogmaals", "Toca de nuevo", "Tocca ancora", "הקש שוב לאישור" },
    /* STR_ACTIVE */
    { "Active", "Aktiv", "Actif", "Actief", "Activo", "Attivo", "פעיל" },
    /* STR_PRESS_KEY_TO_CONFIRM: armed by a key; %s is the key that selects (nav_key_label()) */
    { "Press %s to confirm", "%s zum Bestätigen", "%s pour confirmer", "%s om te bevestigen", "%s para confirmar", "%s per confermare", "לחץ %s לאישור" },

    /* STR_SWITCHING_ACTIVITY */
    { "Switching activity", "Aktivität wechseln", "Changement d'activite", "Activiteit wisselen", "Cambiando actividad", "Cambio attività", "מחליף פעילות" },
    /* STR_SWITCHING_TO */
    { "SWITCHING TO", "WECHSELN ZU", "PASSAGE A", "WISSELEN NAAR", "CAMBIANDO A", "PASSAGGIO A", "עובר אל" },
    /* STR_CONFIGURING_DEVICES */
    { "Configuring devices", "Geräte konfigurieren", "Configuration appareils", "Apparaten instellen", "Configurando equipos", "Configuro dispositivi", "מגדיר מכשירים" },
    /* STR_POWERING_OFF_ALL */
    { "Powering off all devices", "Alle Geräte ausschalten", "Extinction appareils", "Alle apparaten uitschakelen", "Apagando todos los equipos", "Spegnimento dispositivi", "מכבה מכשירים" },
    /* STR_EXECUTING_ACTIONS */
    { "Executing Actions", "Führe Aktionen aus", "Execution actions", "Acties uitvoeren", "Ejecutando acciones", "Esecuzione azioni", "מבצע פעולות" },
    /* STR_PLEASE_WAIT */
    { "Please wait...", "Bitte warten...", "Veuillez patienter...", "Even geduld...", "Por favor espere...", "Attendere...", "נא להמתין..." },
    /* STR_SCREEN_LOCKED_SWITCH */
    { "Screen locked during switch", "Bildschirm gesperrt", "Ecran verrouille", "Scherm vergrendeld", "Pantalla bloqueada", "Schermo bloccato", "המסך נעול בזמן המעבר" },

    /* STR_NO_DEVICES */
    { "No Devices", "Keine Geräte", "Aucun appareil", "Geen apparaten", "Sin dispositivos", "Nessun dispositivo", "אין מכשירים" },
    /* STR_NO_COMMANDS */
    { "No Commands", "Keine Befehle", "Aucune commande", "Geen opdrachten", "Sin comandos", "Nessun comando", "אין פקודות" },
    /* STR_CONFIGURE_IN_WEBUI */
    { "Configure in WebUI", "In WebUI einrichten", "Configurer dans WebUI", "Instellen in WebUI", "Configurar en WebUI", "Configura in WebUI", "הגדר בממשק האינטרנט" },
    /* STR_FOR_THIS_ACTIVITY */
    { "for this activity", "für diese Aktivität", "pour cette activite", "voor deze activiteit", "para esta actividad", "per questa attività", "עבור פעילות זו" },

    /* STR_SYNC_CONFIG_TITLE */
    { "Sync", "Synchronisieren", "Synchronisation", "Synchronisatie", "Sincronizando", "Sincronizzazione", "סנכרון הגדרות" },
    /* STR_UPDATING_FROM_HUB */
    { "Updating from Hub", "Update vom Hub", "Mise a jour via le Hub", "Bijwerken via Hub", "Actualizando desde Hub", "Aggiornamento da Hub", "מעדכן מהרכזת" },
    /* STR_SYNCING_ACTS_MAPS */
    { "Activities and controls", "Sync Aktionen & Tasten...", "Sync activites & touches...", "Activiteiten synchroniseren...", "Sincronizando actividades...", "Sincronizzo attività...", "מסנכרן פעילויות וכפתורים..." },
    /* STR_SCREEN_LOCKED_SYNC */
    { "Screen locked during sync", "Bildschirm gesperrt bei Sync", "Ecran verrouille pendant sync", "Scherm vergrendeld bij sync", "Pantalla bloqueada al sync", "Schermo bloccato in sync", "המסך נעול בזמן הסנכרון" },

    /* STR_OTA_TITLE */
    { "Remote update", "Software-Update", "Mise a jour", "Software-update", "Actualizacion", "Aggiornamento", "עדכון תוכנה אלחוטי" },
    /* STR_UPDATING_FIRMWARE */
    { "Updating firmware", "Firmware wird aktualisiert", "Mise a jour du firmware", "Firmware bijwerken", "Actualizando firmware", "Aggiornamento firmware", "מעדכן תוכנה" },
    /* STR_RECEIVING_OVER_RF */
    { "Receiving from Hub", "Empfange Firmware über RF", "Reception firmware via RF", "Firmware ontvangen via RF", "Recibiendo firmware por RF", "Ricezione firmware via RF", "מקבל תוכנה מהרכזת" },
    /* STR_DO_NOT_POWER_OFF */
    { "Do not power off or undock.", "Nicht ausschalten / abdocken!", "Ne pas eteindre ni retirer!", "Niet uitschakelen / loskoppelen!", "No apagar ni retirar de base!", "Non spegnere o sollevare!", "אין לכבות או להסיר מהמטען!" },
    /* STR_KEEP_CLOSE_TO_HUB */
    { "Keep remote close to Hub.", "Fernbedienung nah am Hub halten.", "Garder pres du Hub.", "Houd dicht bij de Hub.", "Mantenga cerca del Hub.", "Tieni vicino all'Hub.", "השאר את השלט קרוב לרכזת." },
    /* STR_UPDATE_IN_PROGRESS */
    { "Firmware update in progress", "Firmware-Update läuft", "Mise a jour en cours", "Firmware-update bezig", "Actualizacion en curso", "Aggiornamento in corso", "עדכון התוכנה מתבצע" },

    /* STR_RF_HARDWARE_LINK */
    { "RF HARDWARE & LINK", "RF HARDWARE & STATUS", "MATERIEL RF & LIAISON", "RF HARDWARE & VERBINDING", "HARDWARE RF Y ENLACE", "HARDWARE RF E STATO", "חיבור אלחוטי" },
    /* STR_STATUS_PAIRED */
    { "Paired with Hub", "Mit Hub gekoppelt", "Associee au Hub", "Gekoppeld met Hub", "Vinculado al Hub", "Abbinato all'Hub", "מצב: מצומד לרכזת" },
    /* STR_STATUS_NOT_PAIRED */
    { "No Hub paired", "Kein Hub gekoppelt", "Aucun Hub associe", "Geen Hub gekoppeld", "Sin Hub vinculado", "Nessun Hub abbinato", "מצב: לא מצומד" },
    /* STR_STATUS_PAIRING */
    { "Searching for Hub...", "Hub wird gesucht...", "Recherche du Hub...", "Hub zoeken...", "Buscando Hub...", "Ricerca Hub...", "מצב: מצמד כעת..." },
    /* STR_STATUS_FAILED */
    { "Pairing failed", "Kopplung fehlgeschlagen", "Echec du pairage", "Koppelen mislukt", "Error al vincular", "Abbinamento fallito", "מצב: הצימוד נכשל" },
    /* STR_UNPAIR_CONFIRM */
    { "Unpair this Hub?", "Hub entkoppeln?", "Dissocier ce Hub ?", "Hub ontkoppelen?", "Desvincular este Hub?", "Dissociare questo Hub?", "אישור ביטול צימוד" },
    /* STR_WIPE_BONDING_CONF */
    { "Erase pairing and local settings?", "Kopplung & Config löschen?", "Effacer liaison et config?", "Koppeling & config wissen?", "Borrar vinculo y config?", "Cancella associazione e config?", "למחוק צימוד והגדרות מקומיות?" },
    /* STR_CONFIRM_UNPAIR */
    { "Unpair and erase", "Entkoppeln & Löschen", "Confirmer et effacer", "Ontkoppelen & wissen", "Confirmar desvincular", "Conferma e dissocia", "בטל צימוד ומחק" },
    /* STR_CANCEL */
    { "Cancel", "Abbrechen", "Annuler", "Annuleren", "Cancelar", "Annulla", "ביטול" },
    /* STR_STOP_PAIRING */
    { "Stop pairing", "Kopplung stoppen", "Arreter pairage", "Koppelen stoppen", "Detener vinculacion", "Interrompi abbinamento", "עצור צימוד" },
    /* STR_UNPAIR_FROM_HUB */
    { "Unpair from Hub", "Vom Hub trennen", "Dissocier du Hub", "Ontkoppelen van Hub", "Desvincular del Hub", "Disassocia dall'Hub", "בטל צימוד לרכזת" },
    /* STR_START_PAIRING */
    { "Start pairing", "Mit Hub koppeln", "Lancer le pairage", "Koppelen met Hub", "Iniciar vinculacion", "Avvia abbinamento", "התחל צימוד לרכזת" },
    /* STR_REMOTE_NOT_PAIRED */
    { "Set up your remote", "Fernbedienung einrichten", "Configurer la telecommande", "Afstandsbediening instellen", "Configura tu mando", "Configura il telecomando", "השלט אינו מצומד" },
    /* STR_CONNECT_WITH_HUB */
    { "Connect to a Harmony Hub", "Mit Harmony Hub verbinden", "Connecter au Harmony Hub", "Verbind met Harmony Hub", "Conectar con Harmony Hub", "Connetti con Harmony Hub", "התחבר לרכזת Harmony" },
    /* STR_CONTROL_ACTS_DEVS */
    { "to control your devices.", "für Aktionen und Geräte.", "pour gerer les activites.", "voor activiteiten & apparaten.", "para controlar dispositivos.", "per controllare dispositivi.", "לשליטה בפעילויות ומכשירים." },
    /* STR_TAP_BUTTON_TO_PAIR */
    { "Tap button below to pair:", "Unten tippen zum Koppeln:", "Toucher ci-dessous pour pairer:", "Tik hieronder om te koppelen:", "Toque abajo para vincular:", "Tocca sotto per abbinare:", "גע בכפתור למטה לצימוד:" },
    /* STR_PAIR_TO_HUB */
    { "Pair with Hub", "Mit Hub koppeln", "Associer au Hub", "Koppelen met Hub", "Vincular al Hub", "Abbina all'Hub", "צמד לרכזת" },
    /* STR_HOLD_KEYS_TO_PAIR */
    { "Or hold Exit + Menu for 3 s", "oder Exit + Menu 3 s halten", "ou Exit + Menu pendant 3 s", "of houd Exit + Menu 3 s vast", "o mantenga Exit + Menu 3 s", "o tieni Exit + Menu per 3 s", "או החזק Exit + Menu ל־3 שנ׳" },

    /* STR_CAT_CONFIG */
    { "Preferences", "Allgemein", "Preferences", "Voorkeuren", "Preferencias", "Preferenze", "כללי" },
    /* STR_CAT_CONFIG_DESC */
    { "Language and activities", "Bestätigen, Sprache, Sync", "Confirmer, langue, sync", "Bevestigen, taal, sync", "Confirmar, idioma, sync", "Conferma, lingua, sync", "אישור מעבר, שפה וסנכרון" },
    /* STR_CAT_DISPLAY */
    { "Display", "Display", "Affichage", "Scherm", "Pantalla", "Schermo", "תצוגה" },
    /* STR_CAT_DISPLAY_DESC */
    { "Brightness and theme", "Helligkeit, Timeout, Nacht", "Luminosite, delai, nuit", "Helderheid, time-out, nacht", "Brillo, espera, noche", "Luminosità, timeout, notte", "בהירות, כיבוי מסך ולילה" },
    /* STR_CAT_TOUCH */
    { "Controls", "Bedienung", "Commandes", "Bediening", "Controles", "Comandi", "מגע" },
    /* STR_CAT_TOUCH_DESC */
    { "Touch and buttons", "Empfindlichkeit, Tasten", "Sensibilite, touches nav", "Gevoeligheid, navigatie", "Sensibilidad, navegacion", "Sensibilità, navigazione", "רגישות, ניווט וכפתורים" },
    /* STR_CAT_POWER */
    { "Power", "Energie", "Alimentation", "Energie", "Energia", "Alimentazione", "סוללה ושינה" },
    /* STR_CAT_POWER_DESC */
    { "Wake and standby", "Bewegung, Akku, Ruhezustand", "Mouvement, batterie, veille", "Beweging, batterij, slaap", "Giroscopio, bateria, suspender", "Movimento, batteria, sospendi", "התעוררות, סוללה ושינה" },
    /* STR_CAT_SYSTEM */
    { "System", "System", "Systeme", "Systeem", "Sistema", "Sistema", "מערכת" },
    /* STR_CAT_SYSTEM_DESC */
    { "Pairing and reset", "Pairing, Neustart, Reset", "Pairage, redemarrage, reset", "Koppelen, herstarten, reset", "Vinculo, reiniciar, reset", "Abbinamento, riavvio, reset", "צימוד, אתחול ואיפוס" },
    /* STR_CAT_UPDATE */
    { "Updates", "Updates", "Mises a jour", "Updates", "Actualizaciones", "Aggiornamenti", "עדכון תוכנה" },
    /* STR_CAT_UPDATE_DESC */
    { "Remote firmware", "Software-Update & OTA-Sync", "Mise a jour & transfert OTA", "Software-update & OTA", "Actualizacion & OTA", "Aggiornamento e OTA", "עדכון והעברה אלחוטית" },

    /* STR_CONFIRM_SWITCH */
    { "Switch activity", "Umschalten bestätigen", "Confirmer changement", "Wisselen bevestigen", "Confirmar cambio", "Conferma cambio", "אישור מעבר" },
    /* STR_CONFIRM_PROMPT */
    { "Ask first", "FRAGEN", "CONFIRMER", "VRAGEN", "AVISO", "CHIEDI", "שאל" },
    /* STR_CONFIRM_INSTANT */
    { "Instant", "SOFORT", "DIRECT", "DIRECT", "DIRECTO", "SUBITO", "מיידי" },
    /* STR_LANGUAGE */
    { "Language", "Sprache", "Langue", "Taal", "Idioma", "Lingua", "שפה" },
    /* STR_SYNC_CONFIG_HUB */
    { "Sync with Hub", "Config vom Hub holen", "Sync config depuis Hub", "Config van Hub ophalen", "Sincronizar del Hub", "Sincronizza da Hub", "סנכרון מהרכזת" },

    /* STR_DISPLAY_BRIGHTNESS */
    { "Brightness", "Display-Helligkeit", "Luminosite ecran", "Schermhelderheid", "Brillo de pantalla", "Luminosità schermo", "בהירות המסך" },
    /* STR_DISPLAY_TIMEOUT */
    { "Timeout", "Display-Timeout", "Delai d'extinction", "Scherm time-out", "Tiempo de espera", "Timeout schermo", "כיבוי המסך" },
    /* STR_BTN_BACKLIGHT */
    { "Key lights", "Tastenbeleuchtung", "Eclairage touches", "Knopverlichting", "Luz de botones", "Retroilluminazione tasti", "תאורת כפתורים" },
    /* STR_BTN_BACKLIGHT_LEVEL */
    { "Key light level", "Tastenhelligkeit", "Niveau touches", "Knophelderheid", "Nivel luz botones", "Liv. illum. tasti", "עוצמת תאורת כפתורים" },
    /* STR_NIGHT_START */
    { "Night starts", "Nacht beginnt", "Debut nuit", "Nacht begint", "Inicio noche", "Inizio notte", "תחילת הלילה" },
    /* STR_NIGHT_END */
    { "Night ends", "Nacht endet", "Fin nuit", "Nacht eindigt", "Fin noche", "Fine notte", "סיום הלילה" },
    /* STR_DISPLAY_THEME */
    { "Themes", "Designs", "Themes", "Thema's", "Temas", "Temi", "ערכות נושא" },
    /* STR_HOME_LAYOUT */
    { "Layout", "Layout", "Disposition", "Indeling", "Diseño", "Layout", "פריסה" },
    /* STR_HOME_SCREEN_STYLE */
    { "Home screen", "Startseite", "Accueil", "Startscherm", "Inicio", "Home", "מסך הבית" },
    /* STR_HOME_STYLE_THEME_DEFAULT */
    { "Theme default", "Designstandard", "Selon le thème", "Themastandaard", "Según el tema", "Come da tema", "לפי ערכה" },
    /* STR_HOME_STYLE_GRAPHIC_TILES */
    { "Graphic Tiles", "Grafikkacheln", "Tuiles graphiques", "Grafische tegels", "Mosaicos", "Riquadri grafici", "אריחים גרפיים" },
    /* STR_ACTIVITY_BUTTON_LAYOUT */
    { "Activity buttons", "Aktivitätstasten", "Boutons d'activité", "Activiteitsknoppen", "Botones de actividad", "Tasti attività", "כפתורי פעילות" },
    /* STR_INSIDE_ACTIVITY */
    { "Inside an activity", "In einer Aktivität", "Dans une activité", "In een activiteit", "En una actividad", "In un'attività", "בתוך פעילות" },
    /* STR_GRID_LARGE_LABELS */
    { "Large labels", "Grosse Texte", "Grands libellés", "Grote labels", "Etiquetas grandes", "Etichette grandi", "תוויות גדולות" },
    /* STR_GRID_SIDE_LABEL */
    { "Icon beside label", "Symbol neben Text", "Texte à droite", "Pictogram naast label", "Icono al lado", "Icona a lato", "סמל לצד תווית" },
    /* STR_GRID_BELOW_LABEL */
    { "Icon above label", "Symbol über Text", "Texte en dessous", "Pictogram boven label", "Icono encima", "Icona in alto", "סמל מעל תווית" },
    /* STR_GRID_ICONS_ONLY */
    { "Icons only", "Nur Symbole", "Symboles seuls", "Alleen pictogrammen", "Solo iconos", "Solo icone", "סמלים בלבד" },
    /* STR_GRID_SIZE */
    { "Grid size", "Raster", "Grille", "Raster", "Cuadrícula", "Griglia", "גודל רשת" },
    /* STR_SHOW_FOOTER */
    { "Show footer", "Fussleiste", "Barre du bas", "Voetbalk", "Barra inferior", "Barra in basso", "סרגל תחתון" },
    /* STR_CLEAN_WAKE */
    { "Clean Wake", "Sauberes Aufwachen", "Reveil sans neige", "Schoon ontwaken", "Encendido limpio", "Risveglio pulito", "הדלקה חלקה" },
    /* STR_FONT_SIZE */
    { "Text size", "Schriftgrösse", "Taille police", "Lettergrootte", "Tamano fuente", "Dim. carattere", "גודל גופן" },
    /* STR_FONT_NORMAL */
    { "Normal", "NORMAL", "NORMAL", "NORMAAL", "NORMAL", "NORMALE", "רגיל" },
    /* STR_FONT_LARGE */
    { "Large", "GROSS", "GRAND", "GROOT", "GRANDE", "GRANDE", "גדול" },
    /* STR_FONT_XLARGE */
    { "Extra large", "SEHR GROSS", "TRES GRAND", "EXTRA GROOT", "MUY GRANDE", "MOLTO GRANDE", "גדול מאוד" },
    /* STR_FONT_XXLARGE */
    { "XXL", "XXL", "XXL", "XXL", "XXL", "XXL", "XXL" },
    /* STR_ROW_SIZE */
    { "Row Height", "Zeilenhöhe", "Hauteur lignes", "Rijhoogte", "Altura filas", "Altezza righe", "גובה שורות" },
    /* STR_CLOCK_FORMAT */
    { "Clock", "Uhrzeit", "Horloge", "Klok", "Reloj", "Orologio", "שעון" },
    /* STR_NUMPAD_ENABLE */
    { "Number pad", "Ziffernblock", "Pave numerique", "Numeriek blok", "Teclado num.", "Tastierino", "לוח מספרים" },
    /* STR_ACTIVITY_ORDER */
    { "Activity order", "Reihenfolge", "Ordre", "Volgorde", "Orden", "Ordine", "סדר פעילויות" },

    /* STR_TOUCHSCREEN */
    { "Touchscreen", "Touchscreen", "Ecran tactile", "Touchscreen", "Pantalla tactil", "Touchscreen", "מסך מגע" },
    /* STR_CAP_BUTTONS */
    { "Touch keys", "Sensortasten", "Touches capacitives", "Sensorknoppen", "Botones capacitivos", "Tasti capacitivi", "כפתורי מגע" },
    /* STR_TOUCH_SENSITIVITY */
    { "Sensitivity", "Touch-Empfindlichkeit", "Sensibilite tactile", "Aanraakgevoeligheid", "Sensibilidad tactil", "Sensibilità tocco", "רגישות מגע" },
    /* STR_HAPTIC_FEEDBACK */
    { "Vibration", "Vibration", "Vibration", "Trillen", "Vibracion", "Vibrazione", "רטט" },
    /* STR_BREADCRUMBS */
    { "Breadcrumbs", "Brotkrumen", "Fil d'Ariane", "Kruimelpad", "Migas de pan", "Briciole", "פירורי לחם" },

    /* STR_TILT_WAKE */
    { "Raise to wake", "Beim Anheben wecken", "Reveil au mouvement", "Ontwaken bij optillen", "Encender al mover", "Risveglio al movimento", "התעוררות בהרמה" },
    /* STR_DEEP_STANDBY */
    { "Deep standby", "Tiefschlaf", "Veille profonde", "Diepe slaapstand", "Suspension profunda", "Sospensione profonda", "שינה עמוקה" },
    /* STR_BATTERY_LEVEL */
    { "Battery Level", "Akkustand", "Niveau batterie", "Batterijniveau", "Nivel de bateria", "Livello batteria", "רמת סוללה" },
    /* STR_BATTERY_DISPLAY */
    { "Battery display", "Batterieanzeige", "Affichage pile", "Batterijweergave", "Vista bateria", "Vista batteria", "תצוגת סוללה" },
    /* STR_BATTERY_ICON */
    { "Icon", "Symbol", "Icone", "Icoon", "Icono", "Icona", "סמל" },
    /* STR_BATTERY_PERCENT */
    { "Percent", "Prozent", "Pourcent", "Procent", "Porcentaje", "Percentuale", "אחוזים" },
    /* STR_BATTERY_FILLED */
    { "Filled + %", "Gefüllt + %", "Remplie + %", "Gevuld + %", "Rellena + %", "Riempita + %", "ממולא + %" },
    /* STR_BATTERY_LEVEL_NUMBER */
    { "Icon + %", "Symbol + %", "Icone + %", "Icoon + %", "Icono + %", "Icona + %", "סמל + %" },
    /* STR_BATTERY_VOLTAGE */
    { "Battery Voltage", "Akkuspannung", "Tension batterie", "Batterijspanning", "Voltaje de bateria", "Tensione batteria", "מתח סוללה" },
    /* STR_SUSPEND_RAM */
    { "Suspend", "Ruhezustand (RAM)", "Mettre en veille (RAM)", "Slaapstand (RAM)", "Suspender a RAM", "Sospendi in RAM", "כניסה לשינה" },

    /* STR_USB_ETHERNET */
    { "USB Ethernet", "USB-Ethernet", "Ethernet USB", "USB-ethernet", "Ethernet USB", "Ethernet USB", "רשת דרך USB" },
    /* STR_DEBUG_LOGGING */
    { "Debug log", "Debug-Protokoll", "Journal debogage", "Debug-logboek", "Registro depuracion", "Log di debug", "יומן אבחון" },
    /* STR_RF_PAIRING_LINK */
    { "Hub pairing", "Kopplung", "Association", "Koppelen", "Vinculacion", "Abbinamento", "צימוד וחיבור" },
    /* STR_REBOOT_REMOTE */
    { "Restart remote", "Fernbedienung neustarten", "Redemarrer telecommande", "Afstandsbediening herstarten", "Reiniciar mando", "Riavvia telecomando", "אתחול השלט" },
    /* STR_FACTORY_RESET */
    { "Factory reset", "Auf Werkseinstellungen", "Reinitialisation usine", "Fabrieksreset", "Restablecer fabrica", "Ripristino fabbrica", "שחזור למקור" },

    /* STR_PULL_FIRMWARE_OTA */
    { "Install from Hub", "OTA-Firmware vom Hub laden", "Telecharger OTA depuis Hub", "Firmware OTA van Hub laden", "Descargar OTA desde Hub", "Scarica OTA da Hub", "עדכון מהרכזת" },
    /* STR_CHECK_UPDATES */
    { "Check for updates", "Nach Updates suchen", "Verifier mises a jour", "Zoeken naar updates", "Buscar actualizaciones", "Verifica aggiornamenti", "בדוק עדכונים" },

    /* STR_CANCEL_KEEP_SYSTEM */
    { "CANCEL - KEEP SYSTEM", "ABBRECHEN - BEIBEHALTEN", "ANNULER - GARDER SYSTEME", "ANNULEREN - BEHOUDEN", "CANCELAR - MANTENER", "ANNULLA - MANTIENI", "ביטול - השאר את המערכת" },
    /* STR_PROCEED_TO_RESET */
    { "Continue", "WEITER ZUM RESET >", "CONTINUER RESET >", "VERDER MET RESET >", "CONTINUAR RESET >", "PROCEDI AL RESET >", "המשך לשחזור >" },
    /* STR_NO_GO_BACK */
    { "NO, GO BACK", "NEIN, ZURÜCK", "NON, RETOUR", "NEE, GA TERUG", "NO, VOLVER", "NO, TORNA INDIETRO", "לא, חזור" },
    /* STR_YES_RESET_REMOTE */
    { "Restore now", "JA, JETZT ZURÜCKSETZEN", "OUI, REINITIALISER", "JA, NU RESETTEN", "SI, RESTAURAR AHORA", "SÌ, RIPRISTINA ORA", "כן, שחזר כעת" },
    /* STR_CANCEL_DO_NOT_REBOOT */
    { "CANCEL - DO NOT REBOOT", "ABBRECHEN - NICHT NEUSTARTEN", "ANNULER - NE PAS REDEMARRER", "ANNULEREN - NIET HERSTARTEN", "CANCELAR - NO REINICIAR", "ANNULLA - NON RIAVVIARE", "ביטול - ללא אתחול" },
    /* STR_REBOOT_REMOTE_NOW */
    { "Restart now", "JETZT NEUSTARTEN", "REDEMARRER MAINTENANT", "NU HERSTARTEN", "REINICIAR AHORA", "RIAVVIA ORA", "אתחל את השלט כעת" },
    /* STR_CANCEL_STAY_AWAKE */
    { "CANCEL - STAY AWAKE", "ABBRECHEN - WACH BLEIBEN", "ANNULER - RESTER ACTIF", "ANNULEREN - WAAK BLIJVEN", "CANCELAR - SEGUIR ACTIVO", "ANNULLA - RESTA ATTIVO", "ביטול - הישאר ער" },
    /* STR_SUSPEND_TO_RAM_NOW */
    { "Sleep now", "JETZT IN RUHEZUSTAND", "METTRE EN VEILLE MAINTENANT", "NU NAAR SLAAPSTAND", "SUSPENDER AHORA", "SOSPENDI ORA", "כניסה לשינה כעת" },

    /* STR_NOTICE_NAV_MOVED */
    { "Nav moved to bottom buttons", "Nav auf untere Tasten gelegt", "Nav deplacee vers touches bas", "Nav naar onderste knoppen", "Nav movida a botones inferiores", "Nav spostata sui tasti inferiori", "הניווט עבר לכפתורים התחתונים" },
    /* STR_NOTICE_NAV_DPAD */
    { "Navigate with D-pad and OK", "Nav mit Steuerkreuz und OK", "Nav avec le pave et OK", "Navigeer met pijltjes en OK", "Navega con las flechas y OK", "Naviga con le frecce e OK", "ניווט עם החצים ו־OK" },
    /* STR_NOTICE_HUB_NOT_CONNECTED */
    { "Hub not connected", "Hub nicht verbunden", "Hub non connecte", "Hub niet verbonden", "Hub no conectado", "Hub non connesso", "אין חיבור לרכזת" },
    /* STR_NOTICE_SYNCING */
    { "Syncing config from Hub...", "Sync mit Hub...", "Sync depuis le Hub...", "Syncen vanaf Hub...", "Sincronizando del Hub...", "Sincronizzazione da Hub...", "מסנכרן הגדרות מהרכזת..." },
    /* STR_NOTICE_REBOOTING */
    { "Rebooting OS...", "Betriebssystem startet neu...", "Redemarrage du systeme...", "Systeem herstarten...", "Reiniciando SO...", "Riavvio del sistema...", "מאתחל מערכת..." },
    /* STR_NOTICE_RESTARTING */
    { "Restarting Remote...", "Fernbedienung startet neu...", "Redemarrage telecommande...", "Afstandsbediening herstart...", "Reiniciando mando...", "Riavvio telecomando...", "מפעיל מחדש את השלט..." },
    /* STR_NOTICE_RESTORING */
    { "Restoring stock & rebooting...", "Werkseinstellung & Neustart...", "Restauration Logitech...", "Herstellen en herstarten...", "Restaurando y reiniciando...", "Ripristino e riavvio...", "משחזר למקור ומאתחל..." },
    /* STR_NOTICE_LANG_CHANGED */
    { "Language changed", "Sprache geändert", "Langue modifiee", "Taal gewijzigd", "Idioma cambiado", "Lingua modificata", "השפה שונתה" },
    /* STR_KEY_HINT_TITLE */
    { "Remote shortcuts", "Navigation geändert", "Navigation deplacee", "Navigatie verplaatst", "Navegacion movida", "Navigazione spostata", "ניווט בשלט" },
    /* STR_KEY_HINT_ACTIVITIES */
    { "Activities key: activity list", "Aktivitäten-Taste: Liste", "Touche Activites: liste", "Activiteiten-toets: lijst", "Tecla Actividades: lista", "Tasto Attività: elenco", "כפתור פעילויות: רשימת פעילויות" },
    /* STR_KEY_HINT_DEVICES */
    { "Devices key: all devices", "Geräte-Taste: alle Geräte", "Touche Appareils: appareils", "Apparaten-toets: apparaten", "Tecla Dispositivos: todos", "Tasto Dispositivi: tutti", "כפתור מכשירים: כל המכשירים" },
    /* STR_KEY_HINT_OFF */
    { "Off key: power off", "Aus-Taste: ausschalten", "Touche Off: eteindre", "Uit-toets: uitschakelen", "Tecla Off: apagar", "Tasto Off: spegni", "כפתור Off: כיבוי" },
    /* STR_KEY_HINT_MENU */
    { "Gear or hold Activities: menu", "Zahnrad/Halten: Menü", "Engrenage/maintien: menu", "Tandwiel/vasthouden: menu", "Engranaje/mantener: menu", "Ingranaggio/tieni: menu", "גלגל שיניים או החזק פעילויות" },
    /* STR_KEY_HINT_DISMISS */
    { "Press any key to continue", "Taste drücken", "Appuyez sur une touche", "Druk op een toets", "Pulse una tecla", "Premi un tasto", "לחץ על כפתור להמשך" },
    /* STR_HUB_SILENT */
    { "Hub?", "Hub?", "Hub?", "Hub?", "Hub?", "Hub?", "רכזת?" },
    /* STR_LINK_TITLE */
    { "RF link to the Hub", "Funk zum Hub", "Liaison radio au Hub", "Radioverbinding met Hub", "Enlace de radio al Hub", "Collegamento radio all'Hub", "חיבור אלחוטי לרכזת" },
    /* STR_LINK_UP */
    { "Link up", "Verbunden", "Liaison active", "Verbonden", "Enlace activo", "Collegato", "חיבור פעיל" },
    /* STR_LINK_REPLIES */
    { "Hub replies", "Hub-Antworten", "Reponses du Hub", "Hub-antwoorden", "Respuestas del Hub", "Risposte dell'Hub", "תשובות מהרכזת" },
    /* STR_LINK_LAST_FRAME */
    { "Last from Hub", "Zuletzt vom Hub", "Dernier du Hub", "Laatst van Hub", "Ultimo del Hub", "Ultimo dall'Hub", "עדכון אחרון" },
    /* STR_LINK_LOST */
    { "Link lost", "Verbindung verloren", "Liaison perdue", "Verbinding verloren", "Enlace perdido", "Collegamento perso", "החיבור אבד" },
    /* STR_LINK_HUB_SILENT */
    { "Hub is not answering", "Hub antwortet nicht", "Le Hub ne repond pas", "Hub antwoordt niet", "El Hub no responde", "L'Hub non risponde", "הרכזת אינה מגיבה" },
    /* STR_HELP */
    { "Help", "Hilfe", "Aide", "Help", "Ayuda", "Aiuto", "עזרה" },
    /* STR_HELP_RESENDING */
    { "Re-sending commands...", "Sende Befehle erneut...", "Renvoi des commandes...", "Opdrachten opnieuw...", "Reenviando comandos...", "Reinvio dei comandi...", "שולח פקודות שוב..." },
    /* STR_HELP_IS_IT_ON */
    { "Is it on?", "Ist es an?", "Est-il allume ?", "Staat het aan?", "Esta encendido?", "È acceso?", "המכשיר פועל?" },
    /* STR_HELP_DEVICE_N_OF */
    { "Device %d of %d", "Gerät %d von %d", "Appareil %d sur %d", "Apparaat %d van %d", "Dispositivo %d de %d", "Dispositivo %d di %d", "מכשיר %d מתוך %d" },
    /* STR_YES */
    { "Yes", "Ja", "Oui", "Ja", "Si", "Sì", "כן" },
    /* STR_NO */
    { "No", "Nein", "Non", "Nee", "No", "No", "לא" },
    /* STR_HELP_SWITCHED_ON */
    { "Switched on: %d", "Eingeschaltet: %d", "Allumes : %d", "Aangezet: %d", "Encendidos: %d", "Accesi: %d", "הופעלו: %d" },
    /* STR_HELP_ALL_ON */
    { "Everything should be on", "Alles sollte an sein", "Tout devrait etre allume", "Alles zou aan moeten staan", "Todo deberia estar encendido", "Tutto dovrebbe essere acceso", "כל המכשירים אמורים לפעול" },
    /* STR_HELP_BUSY */
    { "Hub is busy, try again", "Hub beschäftigt", "Hub occupe, reessayez", "Hub bezig, probeer opnieuw", "Hub ocupado, reintente", "Hub occupato, riprova", "הרכזת עסוקה, נסה שוב" },
    /* STR_HELP_FAILED */
    { "Help could not run", "Hilfe nicht möglich", "Aide impossible", "Help kon niet starten", "No se pudo ejecutar", "Aiuto non disponibile", "לא ניתן להפעיל עזרה" },
    /* STR_HELP_BACK_CLOSES */
    { "Back: close", "Zurück: schliessen", "Retour : fermer", "Terug: sluiten", "Atras: cerrar", "Indietro: chiudi", "חזרה: סגירה" },
    /* STR_CHARGING */
    { "Charging", "Wird geladen", "En charge", "Opladen", "Cargando", "In carica", "בטעינה" },
    /* STR_NUMPAD */
    { "Number pad", "Ziffernblock", "Pave numerique", "Cijferblok", "Teclado numerico", "Tastierino", "לוח מספרים" },
    /* STR_NUMPAD_ENTER: the Enter key of the number pad, at most 6 letters */
    { "Enter", "Enter", "Entree", "Enter", "Intro", "Invio", "אישור" },
    /* STR_FAVORITES */
    { "Favorites", "Favoriten", "Favoris", "Favorieten", "Favoritos", "Preferiti", "מועדפים" },
    /* STR_CONFIRM_QUESTION */
    { "Confirm?", "Bestätigen?", "Confirmer?", "Bevestigen?", "Confirmar?", "Conferma?", "לאשר?" },
    /* STR_PRESS_AGAIN_TO_CONFIRM */
    { "Press again to confirm", "Erneut drücken", "Appuyer encore", "Druk nogmaals", "Pulsa de nuevo", "Premi ancora", "לחץ שוב לאישור" },
    /* STR_GESTURES_HINT */
    { "Swipe or tap anywhere", "Überall wischen oder tippen", "Balayez ou touchez partout", "Veeg of tik waar je wilt", "Desliza o toca donde sea", "Scorri o tocca ovunque", "החלק או הקש בכל מקום" },
    /* STR_SLEEP_TIMER */
    { "Sleep Timer", "Sleep-Timer", "Minuterie", "Slaaptimer", "Temporizador", "Timer spegnimento", "טיימר כיבוי" },
    /* STR_SLEEP_NOT_SET */
    { "Not set", "Nicht gesetzt", "Non reglee", "Niet ingesteld", "Sin programar", "Non impostato", "לא הוגדר" },
    /* STR_SLEEP_OFF_IN */
    { "Off in %d min", "Aus in %d Min.", "Arret dans %d min", "Uit over %d min", "Apagado en %d min", "Spento tra %d min", "כיבוי בעוד %d דקות" },
    /* STR_SLEEP_CANCELLED */
    { "Timer cancelled", "Timer abgebrochen", "Minuterie annulee", "Timer geannuleerd", "Temporizador cancelado", "Timer annullato", "הטיימר בוטל" },
    /* STR_SLEEP_CANCEL */
    { "Cancel timer", "Timer abbrechen", "Annuler", "Timer annuleren", "Cancelar", "Annulla timer", "ביטול הטיימר" },
    /* STR_SLEEP_ASKING */
    { "Asking the Hub...", "Frage den Hub...", "Demande au Hub...", "Hub vragen...", "Consultando el Hub...", "Richiesta all'Hub...", "פונה לרכזת..." },
    /* STR_SLEEP_NO_ACTIVITY */
    { "No activity running", "Keine Aktivität aktiv", "Aucune activite", "Geen activiteit actief", "Ninguna actividad", "Nessuna attività", "אין פעילות פועלת" },
    /* STR_SLEEP_FAILED */
    { "Timer could not be set", "Timer nicht möglich", "Minuterie impossible", "Timer niet ingesteld", "No se pudo programar", "Timer non impostato", "הגדרת הטיימר נכשלה" },
    /* STR_SLEEP_OTHER_ACTIVITY */
    { "The activity changed", "Aktivität gewechselt", "L'activite a change", "Activiteit gewijzigd", "La actividad cambio", "Attività cambiata", "הפעילות השתנתה" },
    /* STR_SLEEP_MINUTES */
    { "%d min", "%d Min.", "%d min", "%d min", "%d min", "%d min", "%d דק׳" },
    /* STR_SLEEP_HOURS */
    { "%d h", "%d Std.", "%d h", "%d u", "%d h", "%d h", "%d שע׳" },
    /* STR_SLEEP_HOURS_MINUTES */
    { "%d h %d", "%d Std. %d", "%d h %d", "%d u %d", "%d h %d", "%d h %d", "%d:%02d שע׳" },
    /* STR_DETAIL_BUSY_SUSPEND_AFTER_THE_TRANSFER */
    { "Busy: suspend after the transfer", "Belegt: Schlaf nach Transfer", "Occupe: veille apres transfert", "Bezig: slaap na overdracht", "Ocupado: suspender al terminar", "Occupato: sospendi a fine trasfer.", "עסוק: שינה לאחר ההעברה" },
    /* STR_DETAIL_UNPLUG_USB_FIRST */
    { "Unplug USB first!", "Zuerst USB trennen!", "Debranchez l'USB d'abord!", "Koppel eerst USB los!", "Desconecte el USB primero!", "Scollega prima l'USB!", "נתק תחילה את כבל USB!" },
    /* STR_DETAIL_SUSPENDING_SYSTEM */
    { "Suspending system...", "System geht in Ruhezustand...", "Mise en veille du systeme...", "Systeem in slaapstand...", "Suspendiendo el sistema...", "Sospensione del sistema...", "נכנס לשינה..." },
    /* STR_DETAIL_FORMAT_UPDATE */
    { "Update", "Update", "MAJ", "Bijwerken", "Nueva", "Aggiorna", "עדכון" },
    /* STR_DETAIL_FORMAT_SYNC */
    { "Sync", "Sync", "Sync", "Sync", "Sync", "Sync", "סנכרון" },
    /* STR_DETAIL_REVERT_TO_STOCK_FIRMWARE */
    { "Restore Logitech software", "Logitech wiederherstellen", "Restaurer logiciel Logitech", "Logitech-software herstellen", "Restaurar software Logitech", "Ripristina software Logitech", "שחזור לתוכנת המקור" },
    /* STR_DETAIL_REMOVES_CUSTOM_SOFTWARE */
    { "Removes Harmony-NG and", "Entfernt Harmony-NG und", "Supprime Harmony-NG et", "Verwijdert Harmony-NG en", "Elimina Harmony-NG y", "Rimuove Harmony-NG e", "מסיר את התוכנה המותאמת" },
    /* STR_DETAIL_AND_RESTORES_OFFICIAL_LOGITECH_UI */
    { "restores the Logitech interface.", "stellt die Logitech-UI wieder her.", "restaure l'interface Logitech.", "herstelt de Logitech-interface.", "restaura la interfaz Logitech.", "ripristina l'interfaccia Logitech.", "ומחזיר את ממשק Logitech." },
    /* STR_DETAIL_DELETES_SETTINGS_HUB_NAMES */
    { "Erases settings, Hub names,", "Löscht Config, Hub-Namen,", "Efface reglages, noms du Hub,", "Wist instellingen, Hub-namen,", "Borra ajustes, nombres Hub,", "Cancella config, nomi Hub,", "מוחק הגדרות ושמות מהרכזת," },
    /* STR_DETAIL_LOGS_AND_SSH_KEYS */
    { "logs and SSH keys.", "Logs und SSH-Schlüssel.", "journaux et cles SSH.", "logs en SSH-sleutels.", "registros y claves SSH.", "log e chiavi SSH.", "יומנים ומפתחות SSH." },
    /* STR_DETAIL_ARE_YOU_ABSOLUTELY_SURE */
    { "Confirm reset", "Reset bestätigen", "Confirmer la reinit.", "Reset bevestigen", "Confirmar restauracion", "Conferma ripristino", "האם אתה בטוח?" },
    /* STR_DETAIL_REMOTE_WILL_RESTORE_STOCK_STARTUP */
    { "The remote will save changes", "Änderungen werden gespeichert", "Les changements sont sauves", "Wijzigingen worden bewaard", "Se guardaran los cambios", "Le modifiche saranno salvate", "השלט יחזיר את אתחול המקור," },
    /* STR_DETAIL_SYNC_FLASH_AND_REBOOT_TO_LOGITECH */
    { "and restore Logitech software.", "und Logitech wiederhergestellt.", "et Logitech est restaure.", "en Logitech wordt hersteld.", "y se restaurara Logitech.", "e Logitech verrà ripristinato.", "ישמור ויעבור לתוכנת Logitech." },
    /* STR_DETAIL_THE_RF_PAIRING_IS_KEPT */
    { "Hub pairing is kept.", "Hub-Kopplung bleibt erhalten.", "Le pairage Hub est conserve.", "Hub-koppeling blijft behouden.", "Se conserva el vinculo Hub.", "L'abbinamento Hub resta.", "הצימוד האלחוטי נשמר." },
    /* STR_DETAIL_DEVICE_REBOOTS_IMMEDIATELY */
    { "The remote restarts now.", "Fernbedienung startet neu.", "La telecommande redemarre.", "Afstandsbediening herstart.", "El mando reinicia ahora.", "Il telecomando si riavvia.", "השלט יאתחל מייד." },
    /* STR_DETAIL_RESTART_REMOTE_CLEANLY */
    { "The remote will restart and", "Fernbedienung startet neu und", "La telecommande redemarre et", "Afstandsbediening herstart en", "El mando reiniciara y se", "Il telecomando si riavvia e", "הפעלה מחדש של השלט." },
    /* STR_DETAIL_SAVED_CONFIGS_AND_PAIRED_HUB */
    { "reconnect to your Hub.", "verbindet sich mit dem Hub.", "se reconnecte au Hub.", "verbindt weer met uw Hub.", "reconectara a su Hub.", "si riconnette all'Hub.", "ההגדרות והחיבור לרכזת" },
    /* STR_DETAIL_CONNECTION_WILL_BE_RESTORED */
    { "Your settings will be saved.", "Einstellungen bleiben erhalten.", "Vos reglages sont conserves.", "Uw instellingen worden bewaard.", "Sus ajustes se guardaran.", "Le impostazioni saranno salvate.", "יישמרו לאחר ההפעלה." },
    /* STR_DETAIL_DEVICE_REBOOTS_IN_A_FEW_SECONDS */
    { "This takes a few seconds.", "Das dauert einige Sekunden.", "Cela prend quelques secondes.", "Dit duurt enkele seconden.", "Esto tarda unos segundos.", "Richiede pochi secondi.", "השלט יאתחל בעוד כמה שניות." },
    /* STR_DETAIL_BATTERY_NO_FULL_RESTART */
    { "On battery: no full restart.", "Akku: kein voller Neustart.", "Batterie: redemarrage partiel.", "Batterij: geen volle herstart.", "Con bateria: reinicio parcial.", "A batteria: riavvio parziale.", "בסוללה: ללא אתחול מלא." },
    /* STR_DETAIL_SUSPEND_TO_RAM */
    { "Deep sleep", "Tiefschlaf", "Veille profonde", "Diepe slaap", "Suspension prof.", "Sonno profondo", "כניסה לשינה" },
    /* STR_DETAIL_SUSPENDS_LINUX_KERNEL_TO_RAM */
    { "Save power in standby.", "Strom sparen im Standby.", "Economise l'energie en veille.", "Bespaar stroom in stand-by.", "Ahorra energia en espera.", "Risparmia energia in standby.", "משהה את המערכת לחיסכון." },
    /* STR_DETAIL_WAKES_ON_MOTION_OR_BUTTON */
    { "Lift or press a key to wake.", "Anheben oder Taste zum Wecken.", "Soulever ou touche pour reveil.", "Optillen of toets om te wekken.", "Levante o pulse una tecla.", "Solleva o premi un tasto.", "מתעורר בתנועה או בכפתור." },
    /* STR_DETAIL_NOTICE_UNPLUG_USB_TO_SUSPEND */
    { "Unplug USB to sleep.", "USB trennen für Tiefschlaf.", "Debranchez l'USB pour veille.", "Koppel USB los voor slaap.", "Desconecte USB para dormir.", "Scollega USB per sospendere.", "נתק USB כדי להיכנס לשינה!" },
    /* STR_DETAIL_USB_CHARGING_REJECTS_RAM_SLEEP */
    { "Sleep pauses while charging.", "Beim Laden kein Tiefschlaf.", "Veille suspendue en charge.", "Slaap pauzeert bij laden.", "Pausa al cargar por USB.", "In carica non si sospende.", "אין שינה עמוקה בחיבור USB." },
    /* STR_DETAIL_SUSPENDING_IN_D_SECONDS */
    { "Sleeping in %d s", "Tiefschlaf in %d s", "Veille dans %d s", "Slaap over %d s", "Dormir en %d s", "Sosp. tra %d s", "שינה בעוד %d שניות" },
    /* STR_DETAIL_PUT_REMOTE_DOWN_ON_TABLE */
    { "Set the remote down.", "Fernbedienung ablegen.", "Posez la telecommande.", "Leg de afstandsbediening neer.", "Deje el mando sobre la mesa.", "Appoggia il telecomando.", "הנח את השלט על השולחן." },
    /* STR_DETAIL_REMOTE_SW_V_S */
    { "Remote software  %s", "Remote-Software  %s", "Logiciel telecom.  %s", "Remote-software  %s", "Software mando  %s", "Software telecom.  %s", "גרסת שלט: %s" },
    /* STR_DETAIL_HUB_IMAGE_S_READY */
    { "Version %s available", "Version %s verfügbar", "Version %s disponible", "Versie %s beschikbaar", "Version %s disponible", "Versione %s disponibile", "עדכון: %s [מוכן]" },
    /* STR_DETAIL_HUB_IMAGE_UP_TO_DATE */
    { "Software is up to date", "Software ist aktuell", "Logiciel a jour", "Software is actueel", "Software actualizado", "Software aggiornato", "תוכנה: [מעודכנת]" },
    /* STR_DETAIL_BATTERY_D_S */
    { "Battery  %d%%   %s", "Akku  %d%%   %s", "Batterie  %d%%   %s", "Batterij  %d%%   %s", "Bateria  %d%%   %s", "Batteria  %d%%   %s", "סוללה: %d%% (%s)" },
    /* STR_DETAIL_CHARGING */
    { "Charging", "Laden", "En charge", "Opladen", "Cargando", "In carica", "בטעינה" },
    /* STR_DETAIL_READY */
    { "Ready", "Bereit", "Pret", "Klaar", "Listo", "Pronto", "מוכן" },
    /* STR_DETAIL_REQ_40 */
    { "Needs 40%", "Min. 40%", "Min. 40%", "Min. 40%", "Min. 40%", "Min. 40%", "נדרש 40%" },
    /* STR_DETAIL_MOST_USED */
    { "Most used", "Häufigste", "Plus utilises", "Meest gebruikt", "Mas usados", "Più usati", "נפוצות" },
    /* STR_DETAIL_YOURS */
    { "Custom", "Eigene", "Vos choix", "Eigen", "Propios", "Tuoi", "שלך" },
    /* STR_DETAIL_THEME */
    { "Theme", "Design", "Theme", "Thema", "Tema", "Tema", "לפי ערכה" },
    /* STR_DETAIL_LIST */
    { "List", "Liste", "Liste", "Lijst", "Lista", "Elenco", "רשימה" },
    /* STR_DETAIL_GRID */
    { "Grid", "Raster", "Grille", "Raster", "Cuadric.", "Griglia", "רשת" },
    /* STR_DETAIL_CAROUSEL */
    { "Carousel", "Karussell", "Carrousel", "Carrousel", "Carrusel", "Carosello", "קרוסלה" },
    /* STR_DETAIL_FORMAT_LVL_D */
    { "%d / 5", "Stufe %d", "Niv. %d", "Niv. %d", "Niv. %d", "Liv. %d", "רמה %d" },
    /* STR_DETAIL_FORMAT_DS */
    { "%d s", "%d s", "%d s", "%d s", "%d s", "%d s", "%d שנ׳" },
    /* STR_DETAIL_OFF */
    { "Off", "Aus", "Inactif", "Uit", "No", "No", "כבוי" },
    /* STR_DETAIL_ON */
    { "On", "Ein", "Actif", "Aan", "Si", "Sì", "פעיל" },
    /* STR_DETAIL_NIGHT */
    { "Night", "Nacht", "Nuit", "Nacht", "Noche", "Notte", "בלילה" },
    /* STR_DETAIL_LOW */
    { "Low", "Niedrig", "Basse", "Laag", "Baja", "Bassa", "נמוכה" },
    /* STR_DETAIL_NORMAL */
    { "Normal", "Normal", "Normal", "Normaal", "Normal", "Normale", "רגילה" },
    /* STR_DETAIL_HIGH */
    { "High", "Hoch", "Haute", "Hoog", "Alta", "Alta", "גבוהה" },
    /* STR_DETAIL_FORMAT_OFF */
    { "Off", "Aus", "Inactif", "Uit", "No", "No", "כבוי" },
    /* STR_DETAIL_FORMAT_NEVER */
    { "Never", "Nie", "Jamais", "Nooit", "Nunca", "Mai", "לעולם לא" },
    /* STR_DETAIL_FORMAT_AT_ONCE */
    { "At once", "Sofort", "Immediat", "Direct", "Ya", "Subito", "מייד" },
    /* STR_DETAIL_FORMAT_DM */
    { "%d min", "%d min", "%d min", "%d min", "%d min", "%d min", "%d דק׳" },
    /* STR_DETAIL_LINKED */
    { "Linked", "Verbunden", "Lie", "Gekoppeld", "Enlazado", "Collegato", "מחובר" },
    /* STR_DETAIL_OPEN */
    { "Open", "Offen", "Ouvert", "Open", "Abierto", "Aperto", "פתוח" },
    /* STR_THEME_MANUAL */
    { "Colour", "Farbe", "Couleur", "Kleur", "Color", "Colore", "צבע" },
    /* STR_THEME_AUTO */
    { "Auto switch", "Automatisch", "Automatique", "Automatisch", "Automatico", "Automatico", "החלפה אוטומטית" },
    /* STR_THEME_DAY */
    { "Day theme", "Tagdesign", "Theme de jour", "Dagthema", "Tema de dia", "Tema giorno", "ערכת יום" },
    /* STR_THEME_NIGHT */
    { "Night theme", "Nachtdesign", "Theme de nuit", "Nachtthema", "Tema de noche", "Tema notte", "ערכת לילה" },
    /* STR_THEME_ON */
    { "On", "Ein", "Actif", "Aan", "Si", "Sì", "פעיל" },
    /* STR_THEME_OFF */
    { "Off", "Aus", "Inactif", "Uit", "No", "No", "כבוי" },
    /* STR_HOME_KEY */
    { "Home key", "Home-Taste", "Touche Accueil", "Home-toets", "Tecla Inicio", "Tasto Home", "כפתור הבית" },
    /* STR_DEVICES_KEY */
    { "Devices key", "Geräte-Taste", "Touche Appareils", "Apparaten-toets", "Tecla Dispositivos", "Tasto Dispositivi", "כפתור מכשירים" },

    /* STR_KEY_HINT_HOME_ACTIVITIES */
    { "Home key: activity list", "Home-Taste: Liste", "Touche Accueil: liste", "Home-toets: activiteiten", "Tecla Inicio: actividades", "Tasto Home: attività", "כפתור הבית: רשימת פעילויות" },
    /* STR_KEY_HINT_DEVICES_ACTIVITIES */
    { "Devices key: activity list", "Geräte-Taste: Liste", "Touche Appareils: liste", "Apparaten-toets: activiteiten", "Tecla Dispositivos: actividades", "Tasto Dispositivi: attività", "כפתור מכשירים: רשימת פעילויות" },
    /* STR_KEY_HINT_HOME_DEVICES */
    { "Home key: all devices", "Home-Taste: alle Geräte", "Touche Accueil: appareils", "Home-toets: apparaten", "Tecla Inicio: todos", "Tasto Home: tutti", "כפתור הבית: כל המכשירים" },
    /* STR_KEY_HINT_STAR */
    { "Star key: activity list", "Stern-Taste: Liste", "Touche Etoile: liste", "Ster-toets: lijst", "Tecla Estrella: lista", "Tasto Stella: elenco", "כפתור כוכב: רשימת פעילויות" },
    /* STR_KEY_HINT_MENU_STAR */
    { "Gear or hold Star: menu", "Zahnrad/Halten: Menü", "Engrenage/maintien: menu", "Tandwiel/vasthouden: menu", "Engranaje/mantener: menu", "Ingranaggio/tieni: menu", "גלגל שיניים או החזק כוכב" },
    /* STR_ORIGINAL_MENU_HINT_STAR */
    { "Footer or hold Star: menu", "Fussleiste/Halten: Menü", "Pied/maintien: menu", "Voetbalk/vasthouden: menu", "Pie/mantener: menu", "Barra/tieni: menu", "תפריט: למטה או לחיצה ארוכה על כוכב" },
    /* STR_ACTIVITY_OVERVIEW */
    { "Activity", "Aktivität", "Activite", "Activiteit", "Actividad", "Attività", "פעילות" },
    /* STR_WAIT_FOR_HUB */
    { "Waiting for Hub", "Warte auf Hub", "Attente du Hub", "Wacht op Hub", "Esperando al Hub", "Attendo Hub", "ממתין לרכזת" },
    /* STR_SYNC_CONTENTS */
    { "%d activities   %d devices   %d keys", "%d Aktionen   %d Geräte   %d Tasten", "%d activites   %d appareils   %d touches", "%d activiteiten   %d apparaten   %d toetsen", "%d actividades   %d equipos   %d teclas", "%d attività   %d dispositivi   %d tasti", "%d פעילויות   %d מכשירים   %d מקשים" },

    /* STR_ICON_PRIORITY */
    { "Icon priority", "Symbolvorrang", "Priorite icones", "Pictogramkeuze", "Prioridad iconos", "Priorità icone", "עדיפות סמלים" },
    /* STR_ICON_SYNCED */
    { "Synced", "Synchron", "Synchronisees", "Gesynct", "Sincronizados", "Sincronizzate", "מסונכרנים" },
    /* STR_ICON_THEME */
    { "Theme", "Design", "Theme", "Thema", "Tema", "Tema", "ערכה" },
    /* STR_OTA_CHECKING */
    { "Checking update", "Update prüfen", "Verification", "Update controleren", "Verificando", "Verifica in corso", "בדיקת העדכון" },
    /* STR_OTA_INSTALLING */
    { "Installing update", "Installieren", "Installation", "Installeren", "Instalando", "Installazione", "התקנת העדכון" },
    /* STR_OTA_INSTALLED */
    { "Update installed", "Update installiert", "Mise a jour installee", "Update voltooid", "Actualizado", "Aggiornato", "העדכון הותקן" },
    /* STR_OTA_INTERRUPTED */
    { "Update paused", "Update pausiert", "Mise a jour en pause", "Update gepauzeerd", "En pausa", "In pausa", "העדכון הושהה" },
    /* STR_OTA_CHECK_FAILED */
    { "Check failed", "Prüfung fehlgeschlagen", "Echec du controle", "Controle mislukt", "Error al verificar", "Verifica fallita", "הבדיקה נכשלה" },
    /* STR_OTA_INSTALL_FAILED */
    { "Install failed", "Installation gescheitert", "Echec installation", "Installatie mislukt", "Error al instalar", "Errore installazione", "ההתקנה נכשלה" },
    /* STR_ORIGINAL_MENU */
    { "MENU", "MENÜ", "MENU", "MENU", "MENU", "MENU", "תפריט" },
    /* STR_EDIT_WEBUI */
    { "Edit in WebUI", "In WebUI bearbeiten", "Modifier via WebUI", "Bewerken in WebUI", "Editar en WebUI", "Modifica in WebUI", "עריכה בממשק האינטרנט" },
    /* STR_EDIT_WEBUI_NOTICE */
    { "Edit activities in the hub WebUI", "In der Hub-WebUI bearbeiten", "Modifier les activites via WebUI", "Bewerk ze in de hub-WebUI", "Editar en la WebUI del hub", "Modifica nella WebUI dell'hub", "עריכה בממשק האינטרנט של הרכזת" },
    /* STR_ORIGINAL_MENU_HINT */
    { "Footer or hold Activities: menu", "Fussleiste/Halten: Menü", "Pied/maintien: menu", "Voetbalk/vasthouden: menu", "Pie/mantener: menu", "Barra/tieni: menu", "תפריט: למטה או לחיצה ארוכה על פעילויות" },
    /* STR_NO_GESTURES */
    { "No gestures configured", "Keine Gesten konfiguriert", "Aucun geste configure", "Geen gebaren ingesteld", "Sin gestos configurados", "Nessun gesto configurato", "לא הוגדרו מחוות" },
    /* STR_ORIGINAL_GESTURE_PAGE */
    { "Gestures", "Gesten", "Gestes", "Gebaren", "Gestos", "Gesti", "מחוות" },
    /* STR_SNAP_ROWS */
    { "Snap to rows", "Zeilen einrasten", "Aligner sur lignes", "Uitlijnen op rijen", "Ajustar a filas", "Allinea alle righe", "הצמדה לשורות" },    /* STR_IR_LEARN */
    { "Learn infrared", "Infrarot lernen", "Apprendre infrarouge", "Infrarood leren", "Aprender infrarrojo", "Apprendi infrarossi", "לימוד אינפרא-אדום" },
    /* STR_IR_LEARN_UNAVAILABLE */
    { "This remote cannot learn infrared", "Kein IR-Lernen auf dieser FB", "Apprentissage IR impossible", "Kan hier geen IR leren", "Este mando no puede aprender", "Apprendimento IR non possibile", "השלט לא יכול ללמוד אינפרא-אדום" },
    /* STR_IR_LEARN_POINT */
    { "Point another remote at the back", "Andere Fernbedienung auf die", "Pointez l'autre telecommande", "Richt andere afstandsbediening", "Apunte otro mando a la parte", "Punta un altro telecomando sul", "כוונו שלט אחר אל גב השלט הזה" },
    /* STR_IR_LEARN_PRESS_ONCE */
    { "of this one and press a key once", "Rückseite richten, 1x drücken", "vers le dos et appuyez une fois", "op de achterkant en druk een keer", "trasera y pulse una vez", "retro e premi un tasto una volta", "ולחצו פעם אחת על מקש" },
    /* STR_IR_LEARN_PRESS_AGAIN */
    { "Received: press the key again", "Empfangen: Taste noch einmal", "Recu: appuyez encore une fois", "Ontvangen: druk nog een keer", "Recibido: pulse otra vez", "Ricevuto: premi di nuovo", "התקבל: לחצו שוב על אותו מקש" },
    /* STR_IR_LEARN_WEAK */
    { "Too weak or short: come closer", "Zu schwach/kurz: näher heran", "Trop faible/court: approchez", "Te zwak/kort: kom dichterbij", "Muy debil o corto: acerquese", "Debole o breve: avvicinati", "חלש או קצר מדי: התקרבו" },
    /* STR_IR_LEARN_SECONDS */
    { "%d s left", "Noch %d s", "Encore %d s", "Nog %d s", "Quedan %d s", "Ancora %d s", "נותרו %d שניות" },
    /* STR_IR_LEARN_LEARNED */
    { "Code learned", "Code gelernt", "Code appris", "Code geleerd", "Codigo aprendido", "Codice appreso", "הקוד נלמד" },
    /* STR_IR_LEARN_DETAILS */
    { "%u kHz, %u frames, %u ms", "%u kHz, %u Rahmen, %u ms", "%u kHz, %u trames, %u ms", "%u kHz, %u frames, %u ms", "%u kHz, %u tramas, %u ms", "%u kHz, %u frame, %u ms", "%u קה\"ץ, %u מסגרות, %u מ\"ש" },
    /* STR_IR_LEARN_SEND */
    { "Send from this remote", "Von hier senden", "Envoyer depuis ici", "Vanaf hier zenden", "Enviar desde aqui", "Invia da qui", "שליחה מהשלט הזה" },
    /* STR_IR_LEARN_AGAIN */
    { "Learn again", "Neu lernen", "Apprendre a nouveau", "Opnieuw leren", "Aprender de nuevo", "Apprendi di nuovo", "ללמוד שוב" },
    /* STR_IR_LEARN_SAVE */
    { "Save to Hub", "Im Hub speichern", "Enregistrer sur le Hub", "Opslaan op Hub", "Guardar en el Hub", "Salva sull'Hub", "שמירה ברכזת" },
    /* STR_IR_LEARN_SAVING */
    { "Sending to the Hub...", "Wird an den Hub gesendet...", "Envoi au Hub...", "Wordt naar Hub gestuurd...", "Enviando al Hub...", "Invio all'Hub...", "שולח לרכזת..." },
    /* STR_IR_LEARN_SAVED */
    { "Sent. Web UI: Add a command", "OK. Web-UI: Befehl hinzufügen", "OK. Web: Ajouter une commande", "OK. Web: Commando toevoegen", "OK. WebUI: Anadir un comando", "OK. Web: Aggiungi un comando", "נשלח. WebUI: Add a command" },
    /* STR_IR_LEARN_SAVED_LATER */
    { "Saved here until the Hub is back", "Gespeichert, bis der Hub da ist", "Garde jusqu'au retour du Hub", "Bewaard tot de Hub terug is", "Guardado: espera al Hub", "Salvato fino al ritorno dell'Hub", "נשמר כאן: יישלח כשהרכזת תחזור" },
    /* STR_IR_LEARN_TIMEOUT */
    { "No signal received", "Kein Signal empfangen", "Aucun signal recu", "Geen signaal ontvangen", "No se recibio senal", "Nessun segnale ricevuto", "לא התקבל אות" },
    /* STR_IR_LEARN_FAILED */
    { "Learning failed", "Lernen fehlgeschlagen", "Echec de l'apprentissage", "Leren mislukt", "Fallo al aprender", "Apprendimento non riuscito", "הלימוד נכשל" },
    /* STR_IR_LEARN_NO_RECEIVER */
    { "The IR receiver gives no signal", "IR-Empfänger ohne Signal", "Recepteur IR sans signal", "IR-ontvanger geeft geen signaal", "El receptor IR no da senal", "Ricevitore IR senza segnale", "מקלט האינפרא-אדום לא נותן אות" },
    /* STR_IR_LEARN_SEND_FAILED */
    { "Could not send", "Senden nicht möglich", "Envoi impossible", "Kan niet zenden", "No se pudo enviar", "Invio non riuscito", "לא ניתן לשלוח" },
    /* STR_IR_LEARN_DONE */
    { "Done", "Fertig", "Termine", "Klaar", "Listo", "Fatto", "סיום" },
    /* STR_APPS: the Apps picker of remote plugins (docs/REMOTE_PLUGINS.md) */
    { "Apps", "Apps", "Apps", "Apps", "Apps", "App", "אפליקציות" },
    /* STR_APPS_NONE */
    { "No apps installed", "Keine Apps installiert", "Aucune app installee", "Geen apps geinstalleerd", "No hay apps instaladas", "Nessuna app installata", "אין אפליקציות מותקנות" },
    /* STR_APP_FAILED */
    { "The app stopped", "Die App wurde beendet", "L'app s'est arretee", "De app is gestopt", "La app se detuvo", "L'app si è fermata", "האפליקציה נעצרה" },
    /* STR_CAT_APPS_DESC: the Apps row of Settings, shown while apps are installed */
    { "Games and tools", "Spiele und Werkzeuge", "Jeux et outils", "Spellen en hulpmiddelen", "Juegos y herramientas", "Giochi e strumenti", "משחקים וכלים" },
    /* STR_PRESS_AGAIN_TO_RESEND_OFF: Off while no activity runs (#534): a second press sends the power offs again */
    { "Press again to resend Off", "Erneut drücken: Aus senden", "Appuyer encore: renvoyer Off", "Druk nogmaals: Uit opnieuw", "Pulsa de nuevo: reenviar Off", "Premi ancora: reinvia Off", "לחץ שוב לשליחת כיבוי חוזרת" },
    /* STR_SENDING_POWER_OFF_AGAIN */
    { "Sending power off again", "Sende Ausschalten erneut", "Renvoi de l'extinction", "Uitschakelen opnieuw", "Reenviando apagado", "Reinvio spegnimento", "שולח כיבוי שוב" },
    /* STR_TAP_AGAIN_TO_RESTART: the running activity's tile, long pressed: a tap then restarts it (#534) */
    { "Tap again to restart", "Erneut tippen: Neustart", "Touchez encore: redemarrer", "Tik nogmaals: herstarten", "Toca de nuevo: reiniciar", "Tocca ancora: riavvia", "הקש שוב להפעלה מחדש" },
    /* STR_PRESS_AGAIN_TO_RESTART */
    { "Press again to restart", "Erneut drücken: Neustart", "Appuyer encore: redemarrer", "Druk nogmaals: herstarten", "Pulsa de nuevo: reiniciar", "Premi ancora: riavvia", "לחץ שוב להפעלה מחדש" },
    /* STR_RESTARTING_ACTIVITY */
    { "Restarting activity", "Aktivität neu starten", "Redemarrage activite", "Activiteit herstarten", "Reiniciando actividad", "Riavvio attività", "מפעיל את הפעילות מחדש" },
    /* STR_STEP_WAITING: the step of a running switch: sent, its result is waited for */
    { "Waiting for an answer", "Warte auf Antwort", "Attend une reponse", "Wacht op antwoord", "Espera respuesta", "Attende risposta", "ממתין לתשובה" },
    /* STR_STEP_SENT */
    { "Sent", "Gesendet", "Envoye", "Verzonden", "Enviado", "Inviato", "נשלח" },
    /* STR_STEP_ACKED: the device, or its transport, said it took the command */
    { "Received", "Empfangen", "Recu", "Ontvangen", "Recibido", "Ricevuto", "התקבל" },
    /* STR_STEP_VERIFIED: the device's state shows the result */
    { "Confirmed", "Bestätigt", "Confirme", "Bevestigd", "Confirmado", "Confermato", "אושר" },
    /* STR_STEP_SKIPPED */
    { "Skipped", "Übersprungen", "Ignore", "Overgeslagen", "Omitido", "Saltato", "דולג" },
    /* STR_STEP_FAILED */
    { "Failed", "Fehlgeschlagen", "Echec", "Mislukt", "Fallo", "Non riuscito", "נכשל" },
    /* STR_STEP_ASK: the step failed and the Hub asks what to do; the question is answered in an app */
    { "Failed: answer in the app", "Fehler: Antwort in der App", "Echec : repondez dans l'app", "Mislukt: antwoord in de app", "Fallo: responda en la app", "Errore: rispondi nell'app", "נכשל: ענה באפליקציה" },
    /* STR_WHY_ALREADY_ON */
    { "already on", "schon an", "deja allume", "al aan", "ya encendido", "già acceso", "כבר פועל" },
    /* STR_WHY_ALREADY_OFF */
    { "already off", "schon aus", "deja eteint", "al uit", "ya apagado", "già spento", "כבר כבוי" },
    /* STR_WHY_ALREADY_SET */
    { "already set", "schon gewählt", "deja choisie", "al gekozen", "ya elegida", "già scelto", "כבר נבחר" },
    /* STR_WHY_NO_ANSWER */
    { "no answer", "keine Antwort", "pas de reponse", "geen antwoord", "sin respuesta", "nessuna risposta", "אין תשובה" },
    /* STR_WHY_NOT_CONNECTED */
    { "not connected", "nicht verbunden", "non connecte", "niet verbonden", "sin conexion", "non connesso", "לא מחובר" },
    /* STR_WHY_REFUSED */
    { "refused", "abgelehnt", "refuse", "geweigerd", "rechazado", "rifiutato", "נדחה" },
    /* STR_WHY_NOT_CONFIRMED: the device's state says otherwise */
    { "not confirmed", "nicht bestätigt", "non confirme", "niet bevestigd", "no confirmado", "non confermato", "לא אושר" },
    /* STR_FIX_LOADING: the list of single fixes of Help */
    { "Checking the devices...", "Prüfe die Geräte...", "Controle des appareils...", "Apparaten controleren...", "Comprobando dispositivos...", "Controllo i dispositivi...", "בודק את המכשירים..." },
    /* STR_FIX_ALL: the first row: the whole Help */
    { "Everything", "Alles", "Tout", "Alles", "Todo", "Tutto", "הכול" },
    /* STR_FIX_ALL_HINT */
    { "Send all commands again", "Alle Befehle erneut senden", "Renvoyer les commandes", "Alle opdrachten opnieuw", "Reenviar los comandos", "Reinvia tutti i comandi", "שליחת כל הפקודות שוב" },
    /* STR_FIX_POWER: a fix that switches the device on, before its hint */
    { "Switch on", "Einschalten", "Allumer", "Aanzetten", "Encender", "Accendi", "הפעלה" },
    /* STR_FIX_IS_OFF */
    { "it is off", "ist aus", "il est eteint", "staat uit", "esta apagado", "è spento", "כבוי" },
    /* STR_FIX_ON_INPUT: %s is the input the device is on */
    { "on %s", "auf %s", "sur %s", "op %s", "en %s", "su %s", "על %s" },
    /* STR_FIX_UNKNOWN */
    { "state unknown", "Zustand unbekannt", "etat inconnu", "status onbekend", "estado desconocido", "stato sconosciuto", "מצב לא ידוע" },
    /* STR_FIX_SENDING */
    { "Sending...", "Sende...", "Envoi...", "Verzenden...", "Enviando...", "Invio...", "שולח..." },
    /* STR_FIX_NO_LIST: the Hub answered, but its list of single fixes did not come */
    { "The list of fixes could not be loaded", "Die Liste konnte nicht geladen werden", "La liste n'a pas pu etre chargee", "De lijst kon niet worden geladen", "No se pudo cargar la lista", "Impossibile caricare l'elenco", "לא ניתן היה לטעון את הרשימה" },
    /* STR_HA_AWAY: the Hub's Home Assistant bridge is not connected */
    { "Home Assistant not connected", "Home Assistant nicht verbunden", "Home Assistant non connecte",
      "Home Assistant niet verbonden", "Home Assistant no conectado", "Home Assistant non connesso",
      "Home Assistant לא מחובר" },
    /* STR_HA_NOT_SENT: the Hub refused a value */
    { "Not sent", "Nicht gesendet", "Non envoye", "Niet verzonden", "No enviado", "Non inviato", "לא נשלח" },
    /* STR_HOME_ASSISTANT: the device list's row for the Home Assistant devices */
    { "Home Assistant", "Home Assistant", "Home Assistant", "Home Assistant", "Home Assistant",
      "Home Assistant", "Home Assistant" },
    /* STR_HA_BY_AREA: shows the Home Assistant groups by area */
    { "Group by area", "Nach Bereich", "Par piece", "Per ruimte", "Por zona", "Per area", "קיבוץ לפי אזור" },
    /* STR_HA_BY_DOMAIN: shows the Home Assistant groups by domain (the default) */
    { "Group by type", "Nach Typ", "Par type", "Per type", "Por tipo", "Per tipo", "קיבוץ לפי סוג" },
    /* STR_HA_NO_AREA: the group of the devices without an area */
    { "No area", "Kein Bereich", "Sans piece", "Geen ruimte", "Sin zona", "Nessuna area", "ללא אזור" },
    /* STR_HA_ROOM: before the temperature of a thermostat's room, "Room 21.5°"; short */
    { "Room", "Raum", "Piece", "Kamer", "Ambiente", "Ambiente", "חדר" },
    /* STR_ACTIVITY_PAGES */
    { "Activity pages", "Getrennte Seiten", "Pages separees", "Aparte pagina's", "Paginas aparte", "Pagine separate", "דפי פעילויות" },
    /* STR_PAGE_WATCH */
    { "Watch", "Ansehen", "Regarder", "Kijken", "Ver", "Guarda", "צפייה" },
    /* STR_PAGE_MUSIC */
    { "Music", "Musik", "Musique", "Muziek", "Musica", "Musica", "מוזיקה" },

    /* STR_NOTICE_ALREADY_ACTIVE */
    { "Activity already active", "Aktivität bereits aktiv", "Activite deja active", "Activiteit al actief", "Actividad ya activa", "Attività già attiva", "הפעילות כבר פועלת" },
    /* STR_NOTICE_NOT_PAIRED_FIRST */
    { "Remote not paired - pair first", "Nicht gekoppelt - erst koppeln", "Non pairee - pairez d'abord", "Niet gekoppeld - koppel eerst", "No vinculado - vincule primero", "Non abbinato - abbina prima", "השלט לא מצומד - צמד תחילה" },
    /* STR_NOTICE_RF_UNAVAILABLE */
    { "RF device unavailable", "RF-Gerät nicht verfügbar", "Peripherique RF indisponible", "RF-apparaat niet beschikbaar", "Dispositivo RF no disponible", "Dispositivo RF non disponibile", "רכיב האלחוט לא זמין" },
    /* STR_NOTICE_HUB_UNPAIRED */
    { "Hub unpaired this remote", "Hub hat Kopplung gelöst", "Le Hub a annule le pairage", "Hub heeft remote ontkoppeld", "El Hub desvinculo este mando", "L'Hub ha annullato l'abbinam.", "הרכזת ביטלה את צימוד השלט" },
    /* STR_NOTICE_RESET_MISSING */
    { "Reset script missing: reinstall first", "Reset-Skript fehlt: neu installieren", "Script reset absent: reinstall.", "Reset-script mist: eerst herinstall.", "Falta script reset: reinstale antes", "Script reset assente: reinstalla", "סקריפט האיפוס חסר: התקן מחדש" },
    /* STR_NOTICE_NO_STOCK_KERNEL */
    { "No stock kernel: roll back first", "Kein Original-Kernel: erst Rollback", "Pas de noyau origine: rollback", "Geen originele kernel: rol terug", "Sin kernel original: revierta antes", "Manca kernel orig.: rollback", "אין עותק של קרנל המקור" },
    /* STR_NOTICE_BATTERY_FMT */
    { "Battery: %d%% (%dmV) %s", "Akku: %d%% (%dmV) %s", "Batterie: %d%% (%dmV) %s", "Batterij: %d%% (%dmV) %s", "Bateria: %d%% (%dmV) %s", "Batteria: %d%% (%dmV) %s", "סוללה: %d%% (%dmV) %s" },
    /* STR_BATTERY_CHG_SHORT */
    { "Chg", "Ldt", "Chg", "Lad", "Crg", "Car", "טוען" },
    /* STR_BATTERY_DIS_SHORT */
    { "Dis", "Ent", "Dec", "Ont", "Dsc", "Sca", "פורק" },
    /* STR_NOTICE_DEBUG_OFF */
    { "Debug Log: DISABLED", "Debug-Log: AUS", "Journal debug: DESACTIVE", "Debug-log: UIT", "Registro depur.: DESACT.", "Log debug: DISATTIVATO", "יומן אבחון: כבוי" },
    /* STR_NOTICE_DEBUG_ON */
    { "Debug Log: ENABLED", "Debug-Log: EIN", "Journal debug: ACTIVE", "Debug-log: AAN", "Registro depur.: ACTIVO", "Log debug: ATTIVO", "יומן אבחון: פעיל" },
    /* STR_NOTICE_LOW_BATTERY_OTA */
    { "Low battery (<40%) - charge", "Akku schwach (<40%) - laden", "Batterie faible (<40%) - charger", "Batterij laag (<40%) - opladen", "Bateria baja (<40%) - cargue", "Batteria bassa (<40%) - carica", "סוללה חלשה (<40%) - חבר מטען" },
    /* STR_NOTICE_REQUESTING_OTA */
    { "Requesting OTA from Hub...", "Fordere OTA vom Hub an...", "Demande OTA au Hub...", "OTA aanvragen bij Hub...", "Solicitando OTA al Hub...", "Richiesta OTA dall'Hub...", "מבקש עדכון מהרכזת..." },
    /* STR_NOTICE_CHECKING_UPDATES */
    { "Checking for updates...", "Suche nach Updates...", "Recherche de mises a jour...", "Zoeken naar updates...", "Buscando actualizaciones...", "Ricerca aggiornamenti...", "בודק עדכונים..." },
    /* STR_PAIR_RF_ERROR_FMT */
    { "RF error %d", "RF-Fehler %d", "Erreur RF %d", "RF-fout %d", "Error RF %d", "Errore RF %d", "שגיאת RF %d" },
    /* STR_BADGE_NEW */
    { "NEW", "NEU", "NOUV.", "NIEUW", "NUEVO", "NUOVO", "חדש" },
    /* STR_BADGE_OK */
    { "OK", "OK", "OK", "OK", "OK", "OK", "תקין" },
    /* STR_STEP_STOP_OLD_ACT */
    { "Stop old act", "Alte Akt. beenden", "Arret ancienne act.", "Oude act. stoppen", "Parar act. anterior", "Ferma att. precedente", "עצירת הפעילות הקודמת" },
    /* STR_STEP_ACTIVITY_SWITCHED */
    { "Activity switched", "Aktivität gewechselt", "Activite changee", "Activiteit gewisseld", "Actividad cambiada", "Attività cambiata", "הפעילות הוחלפה" },
    /* STR_PAIR_REMOTE_RF */
    { "Remote RF", "Fernbed. RF", "RF telecom.", "Afstandsb. RF", "RF mando", "RF telecom.", "אלחוט השלט" },
    /* STR_APP_PAGE: the app of that name as a main page; %s its name */
    { "%s page", "%s-Seite", "Page %s", "%s-pagina", "Pagina %s", "Pagina %s", "דף %s" },
    /* STR_MUTED: in place of the volume, short */
    { "Muted", "Stumm", "Muet", "Gedempt", "Silencio", "Muto", "מושתק" },
    /* STR_UNPAIR_ASKING */
    { "Waiting for the Hub...", "Warte auf den Hub...", "Attente du Hub...", "Wachten op de Hub...", "Esperando al Hub...", "In attesa dell'Hub...", "ממתין לרכזת..." },
    /* STR_UNPAIR_NO_ANSWER */
    { "The Hub did not answer", "Hub antwortet nicht", "Pas de reponse du Hub", "Hub antwoordt niet", "El Hub no responde", "L'Hub non risponde", "הרכזת לא ענתה" },
    /* STR_UNPAIR_STILL_PAIRED */
    { "This remote is still paired.", "Noch mit dem Hub gekoppelt.", "Telecommande toujours associee.", "Nog steeds gekoppeld.", "El mando sigue vinculado.", "Il telecomando resta abbinato.", "השלט עדיין מצומד." },
    /* STR_UNPAIR_STAYS_LISTED */
    { "The Hub still lists this remote. Remove it there too.", "Der Hub zeigt sie weiter an. Auch dort entfernen.", "Le Hub l'affiche encore. La retirer aussi du Hub.", "De Hub toont hem nog. Verwijder hem ook daar.", "El Hub lo sigue mostrando. Quitelo tambien alli.", "L'Hub lo mostra ancora. Rimuovilo anche dall'Hub.", "הרכזת עדיין מציגה את השלט. יש להסירו גם שם." },
    /* STR_UNPAIR_ANYWAY */
    { "Unpair anyway", "Trotzdem trennen", "Dissocier quand meme", "Toch ontkoppelen", "Desvincular igual", "Dissocia comunque", "בטל צימוד בכל זאת" },
    /* STR_TRY_AGAIN */
    { "Try again", "Erneut versuchen", "Reessayer", "Opnieuw proberen", "Reintentar", "Riprova", "נסה שוב" },
    /* STR_NOW_PLAYING */
    { "Now Playing", "Wiedergabe", "Lecture en cours", "Nu aan het spelen", "Reproduciendo", "In riproduzione", "מתנגן כעת" },
    /* STR_NOTHING_PLAYING */
    { "Nothing Playing", "Nichts aktiv", "Rien en lecture", "Niets aan het spelen", "Nada reproduciendo", "Nessuna riproduzione", "אין ניגון" },
    /* STR_NP_START_HINT */
    { "Start playback to control it here", "Wiedergabe starten zur Steuerung", "Lancez la lecture pour controler", "Start afspelen om te bedienen", "Inicia la reproduccion aqui", "Avvia per controllare qui", "הפעל מדיה לשליטה מכאן" },
    /* STR_PAUSED */
    { "Paused", "Pausiert", "En pause", "Gepauzeerd", "En pausa", "In pausa", "מושהה" },
    /* STR_FAILED */
    { "Failed", "Fehlgeschlagen", "Echec", "Mislukt", "Error", "Non riuscito", "נכשל" },
    /* STR_MUTE */
    { "Mute", "Stumm", "Muet", "Dempen", "Silencio", "Muto", "השתק" },
    /* STR_VOL_DOWN */
    { "Vol -", "Laut -", "Vol -", "Vol -", "Vol -", "Vol -", "עוצמה -" },
    /* STR_VOL_UP */
    { "Vol +", "Laut +", "Vol +", "Vol +", "Vol +", "Vol +", "עוצמה +" },
    /* STR_RADIO_SPEED */
    { "Faster radio", "Schnellerer Funk", "Radio plus rapide", "Snellere radio", "Radio mas rapida", "Radio piu veloce", "רדיו מהיר" },
    /* STR_RADIO_GAIN */
    { "Faster updates and pictures", "Schnellere Updates und Bilder", "Mises a jour plus rapides", "Snellere updates en beelden", "Actualiza mas rapido", "Aggiornamenti piu veloci", "עדכונים ותמונות מהר יותר" },
    /* STR_RADIO_IF_HUB */
    { "if your Hub supports it.", "wenn der Hub es kann.", "si le Hub le permet.", "als de Hub het kan.", "si el Hub lo permite.", "se l'Hub lo supporta.", "אם הרכזת תומכת בכך." },
    /* STR_RADIO_IS_ON */
    { "The faster radio is on.", "Schnellerer Funk ist an.", "La radio rapide est active.", "De snellere radio is aan.", "La radio rapida esta activa.", "La radio veloce e attiva.", "הרדיו המהיר פעיל." },
    /* STR_RADIO_BACK */
    { "Put the original back?", "Original wiederherstellen?", "Remettre l'original ?", "Origineel terugzetten?", "Volver al original?", "Ripristinare l'originale?", "להחזיר את המקור?" },
    /* STR_RADIO_ABOUT_A_MINUTE */
    { "No Hub for about a minute.", "Ca. 1 Minute ohne Hub.", "Sans Hub environ 1 minute.", "Ca. 1 minuut geen Hub.", "Sin Hub cerca de 1 minuto.", "Senza Hub circa 1 minuto.", "כדקה ללא רכזת." },
    /* STR_RADIO_KEEP_BATTERY */
    { "Keep the battery in.", "Akku nicht entfernen.", "Ne pas retirer la batterie.", "Laat de batterij zitten.", "No quite la bateria.", "Non togliere la batteria.", "אין להוציא את הסוללה." },
    /* STR_RADIO_INSTALL */
    { "Install", "Installieren", "Installer", "Installeren", "Instalar", "Installa", "התקן" },
    /* STR_RADIO_RESTORE */
    { "Restore original", "Wiederherstellen", "Restaurer", "Herstellen", "Restaurar", "Ripristina", "שחזר מקור" },
    /* STR_RADIO_WRITING */
    { "Changing the radio", "Funk wird umgestellt", "Radio en cours", "Radio wordt aangepast", "Cambiando la radio", "Modifica della radio", "הרדיו מתעדכן" },
    /* STR_RADIO_DONE */
    { "Radio changed", "Funk umgestellt", "Radio modifiee", "Radio aangepast", "Radio cambiada", "Radio modificata", "הרדיו עודכן" },
    /* STR_RADIO_FAILED */
    { "Radio change failed", "Funk: Fehler", "Echec radio", "Radio aanpassen mislukt", "Error de radio", "Errore radio", "עדכון הרדיו נכשל" },
    /* STR_RADIO_UNKNOWN */
    { "Unknown radio firmware", "Unbekannte Funk-Firmware", "Firmware radio inconnu", "Onbekende radiofirmware", "Firmware de radio desconocido", "Firmware radio sconosciuto", "קושחת רדיו לא מוכרת" },
    /* STR_RADIO_UNAVAILABLE */
    { "Update the remote's system", "Zuerst System aktualisieren", "Mettez le systeme a jour", "Werk eerst het systeem bij", "Actualice el sistema", "Aggiorna prima il sistema", "יש לעדכן את מערכת השלט" },
    /* STR_MENUS */
    { "Menus", "Menüs", "Menus", "Menu's", "Menús", "Menu", "תפריטים" },
    /* STR_GROUP_SCREEN */
    { "Screen", "Bildschirm", "Écran", "Scherm", "Pantalla", "Schermo", "מסך" },
    /* STR_GROUP_LOOK */
    { "Look", "Aussehen", "Apparence", "Uiterlijk", "Aspecto", "Aspetto", "מראה" },
    /* STR_GROUP_REMOTE */
    { "Remote", "Fernbedienung", "Télécommande", "Afstandsbediening", "Mando", "Telecomando", "שלט" },
    /* STR_GROUP_TOUCH */
    { "Touch", "Berührung", "Tactile", "Aanraking", "Táctil", "Tocco", "מגע" },
    /* STR_GROUP_KEYS */
    { "Keys", "Tasten", "Touches", "Toetsen", "Teclas", "Tasti", "כפתורים" },
    /* STR_GROUP_WAKE */
    { "Wake and sleep", "Aufwecken und Ruhe", "Réveil et veille", "Wekken en slapen", "Activación y reposo", "Risveglio e riposo", "התעוררות ושינה" },
    /* STR_GROUP_BATTERY */
    { "Battery", "Akku", "Batterie", "Batterij", "Batería", "Batteria", "סוללה" },
    /* STR_GROUP_CONNECTION */
    { "Connection", "Verbindung", "Connexion", "Verbinding", "Conexión", "Connessione", "חיבור" },
    /* STR_GROUP_TOOLS */
    { "Tools", "Werkzeuge", "Outils", "Hulpmiddelen", "Herramientas", "Strumenti", "כלים" },
    /* STR_GROUP_DAY_NIGHT */
    { "Day and night", "Tag und Nacht", "Jour et nuit", "Dag en nacht", "Día y noche", "Giorno e notte", "יום ולילה" },
    /* STR_GROUP_ICONS */
    { "Icons", "Symbole", "Symboles", "Pictogrammen", "Iconos", "Icone", "סמלים" },
};

/* Match the effective language: an English fallback must use English geometry too. */
bool remote_lang_is_rtl(void) {
    if (g_language != REMOTE_LANG_HE) return false;
#ifdef HARMONY_EXTERNAL_TEXT
    return fb_text_support_available();
#else
    return true;
#endif
}

const char *tr_lang(remote_str_id_t id, remote_lang_t lang) {
    if (id < 0 || id >= STR_COUNT) return "";
    if (lang < 0 || lang >= REMOTE_LANG_COUNT) lang = REMOTE_LANG_EN;
#ifdef HARMONY_EXTERNAL_TEXT
    if (lang == REMOTE_LANG_HE && !fb_text_support_available()) lang = REMOTE_LANG_EN;
#endif
    const char *s = g_remote_strings[id][lang];
    if (!s || !s[0]) s = g_remote_strings[id][REMOTE_LANG_EN];
    return s ? s : "";
}

const char *tr(remote_str_id_t id) {
    return tr_lang(id, g_language);
}

const char *remote_lang_code(remote_lang_t lang) {
    switch (lang) {
        case REMOTE_LANG_DE: return "de";
        case REMOTE_LANG_FR: return "fr";
        case REMOTE_LANG_NL: return "nl";
        case REMOTE_LANG_ES: return "es";
        case REMOTE_LANG_IT: return "it";
        case REMOTE_LANG_HE: return "he";
        case REMOTE_LANG_EN:
        default:            return "en";
    }
}

const char *remote_lang_name(remote_lang_t lang) {
    switch (lang) {
        case REMOTE_LANG_DE: return "Deutsch";
        case REMOTE_LANG_FR: return "Francais";
        case REMOTE_LANG_NL: return "Nederlands";
        case REMOTE_LANG_ES: return "Espanol";
        case REMOTE_LANG_IT: return "Italiano";
        case REMOTE_LANG_HE:
#ifdef HARMONY_EXTERNAL_TEXT
            if (!fb_text_support_available()) return "Hebrew (USB)";
#endif
            return "עברית";
        case REMOTE_LANG_EN:
        default:            return "English";
    }
}

remote_lang_t remote_lang_from_code(const char *code) {
    if (!code) return REMOTE_LANG_EN;
    if (strcmp(code,"he")==0 || strcmp(code,"HE")==0 || strcmp(code,"6")==0) return REMOTE_LANG_HE;
    if (strcmp(code, "de") == 0 || strcmp(code, "DE") == 0 || strcmp(code, "1") == 0) return REMOTE_LANG_DE;
    if (strcmp(code, "fr") == 0 || strcmp(code, "FR") == 0 || strcmp(code, "2") == 0) return REMOTE_LANG_FR;
    if (strcmp(code, "nl") == 0 || strcmp(code, "NL") == 0 || strcmp(code, "3") == 0) return REMOTE_LANG_NL;
    if (strcmp(code, "es") == 0 || strcmp(code, "ES") == 0 || strcmp(code, "4") == 0) return REMOTE_LANG_ES;
    if (strcmp(code, "it") == 0 || strcmp(code, "IT") == 0 || strcmp(code, "5") == 0) return REMOTE_LANG_IT;
    return REMOTE_LANG_EN;
}

void remote_lang_cycle(void) {
    g_language = (remote_lang_t)((g_language + 1) % REMOTE_LANG_COUNT);
}
