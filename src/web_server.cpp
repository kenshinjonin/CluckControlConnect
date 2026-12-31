/*
 * CluckControl Connect © 2025 - Auteur : Kenshinjonin
 * Licence : MIT
 *
 * web_server.cpp
 * --------------
 * Gère l'interface web embarquée du système :
 *   - Authentification HTTP basique avec limitation des tentatives par IP
 *   - Protection anti-CSRF des commandes de la porte et de la mise à jour
 *   - Définition des routes (page principale, API JSON, commandes)
 *   - Mise à jour OTA (/update), soumise aux mêmes contrôles que les commandes
 *   - Publication d'informations système (état, position, RSSI, version, etc.)
 *
 * La page HTML est servie depuis la mémoire programme et le JSON est construit
 * dans un tampon fixe : aucune allocation dynamique n'a lieu par requête, ce qui
 * évite de fragmenter le tas au fil des mois de fonctionnement (l'interface est
 * interrogée toutes les deux secondes par chaque onglet ouvert).
 */

#include "web_server.h"
#include <Update.h>
#include <esp_timer.h>
#include <esp_task_wdt.h>
#include <WiFi.h>
#include <WebServer.h>
#include "secrets.h"
#include <Arduino.h>
#include "mqtt_manager.h"
#include "door_controller.h"
#include "time_manager.h"
#include "settings.h"
#include "power_monitor.h"
#include "config.h"
#include "login_guard.h"

namespace {
// --- Paramètres d'authentification ---
const char *www_username = SECRET_WEB_USER;
const char *www_password = SECRET_WEB_PASS;

// En-tête que seule notre propre page peut poser
const char *CSRF_HEADER = "X-Coop-Request";

// --- Vérification de l'authentification HTTP basique ---
bool isAuthenticated(WebServer &server) {
    uint32_t ip = server.client().remoteIP();
    if (LoginGuard::isLocked(ip, millis())) {
        server.send(429, "text/plain", "Trop de tentatives. Reessayez dans quelques minutes.");
        return false;
    }
    if (server.authenticate(www_username, www_password)) {
        LoginGuard::clear(ip, millis());
        return true;
    }
    // Ne compter que les requêtes portant des identifiants (mauvais mot de passe) :
    // la première requête d'un navigateur n'a pas encore de header Authorization
    if (server.hasHeader("Authorization")) {
        LoginGuard::recordFailure(ip, millis());
    }
    server.requestAuthentication();
    return false;
}

// --- Protection anti-CSRF des commandes ---
// Les identifiants HTTP Basic sont renvoyés automatiquement par le navigateur,
// y compris sur un POST de formulaire déclenché par un site tiers : sans
// contrôle, une page malveillante visitée par l'utilisateur pourrait ouvrir la
// porte. L'en-tête personnalisé impose un preflight CORS, auquel on ne répond
// pas. Le contrôle de l'en-tête Host bloque en complément le DNS rebinding, qui
// permettrait sinon à l'attaquant de se présenter comme la même origine.
bool isTrustedRequest(WebServer &server) {
    if (!server.hasHeader(CSRF_HEADER)) return false;

    String host = server.hostHeader();
    int colon = host.indexOf(':');
    if (colon >= 0) host = host.substring(0, colon);

    IPAddress parsed;
    return parsed.fromString(host); // N'accepte qu'une adresse IP littérale
}

// --- Page principale, servie depuis la mémoire programme ---
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang='fr'><head>
<meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'>
<title>Poulailler - Controle de la Porte</title>
<style>
body{font-family:sans-serif;background:#f4f4f4;margin:0;padding:0;color:#222}
h1{background:#4CAF50;color:#fff;padding:12px;margin:0;font-size:1.3em}
section{margin:16px}
button{padding:10px 20px;margin:5px;font-size:16px;cursor:pointer}
div.status{margin:8px 0;padding:10px;background:#fff;border-radius:5px;box-shadow:0 2px 4px #ccc}
footer{margin:20px;text-align:center;color:#888;font-size:.85em}
label{display:flex;justify-content:space-between;align-items:center;gap:12px}
h2{font-size:1.1em}
.offline{color:#c00;font-weight:bold}
</style></head><body>
<h1>Poulailler - Controle de la Porte</h1>
<section>
<div class='status'><b>Etat de la porte :</b> <span id='doorState'>?</span></div>
<div class='status'><b>Position :</b> <span id='doorPosition'>?</span></div>
<div class='status'><b>Fin de course haut :</b> <span id='limitUpper'>?</span> | <b>Fin de course bas :</b> <span id='limitLower'>?</span></div>
<div class='status'><b>Bouton poussoir :</b> <span id='buttonState'>?</span></div>
<div class='status'><b>Ouverture :</b> <span id='sunrise'>?</span> | <b>Fermeture :</b> <span id='sunset'>?</span></div>
<div class='status'><b>Tension :</b> <span id='voltage'>?</span> | <b>Courant :</b> <span id='current'>?</span> | <b>Max du dernier mouvement :</b> <span id='peakCurrent'>?</span></div>
<div class='status'><b>MQTT :</b> <span id='mqtt'>?</span> | <b>RSSI WiFi :</b> <span id='wifiRssi'>?</span> dBm</div>
<div class='status'><b>Uptime :</b> <span id='uptime'>?</span> s</div>
<div class='status'><b>Dernier evenement :</b> <span id='lastEvent'>?</span></div>
<div class='status'><b>Alerte :</b> <span id='alert'>?</span></div>
<div>
<button onclick="cmd('OPEN')">Ouvrir</button>
<button onclick="cmd('CLOSE')">Fermer</button>
<button onclick="cmd('STOP')">Stop</button>
<div id='cmdError' class='offline' role='alert'></div>
</div>
<h2>Reglages</h2>
<div id='settings'></div>
<p><a href='/update'>Mise a jour OTA</a></p>
</section>
<footer>CluckControl Connect &copy; 2025 - firmware <span id='firmware'>?</span></footer>
<script>
function post(url,body){
  return fetch(url,{method:'POST',
    headers:{'X-Coop-Request':'1','Content-Type':'application/x-www-form-urlencoded'},body:body})
  .then(r=>r.ok?'':r.text().then(t=>'Commande refusee : '+t))
  .catch(()=>'Commande non transmise : controleur injoignable')
  .then(m=>set('cmdError',m));
}
function cmd(a){post('/cmd','action='+a).then(refresh);}
function field(s){
  let e;
  if(s.kind=='select'){
    e=document.createElement('select');
    s.options.split(',').forEach(o=>e.add(new Option(o)));
    e.value=s.value;
  }else{
    e=document.createElement('input');
    if(s.kind=='switch'){e.type='checkbox';e.checked=s.value=='ON';}
    else{
      e.type=s.kind;
      if(s.kind=='number'){e.min=s.min;e.max=s.max;e.step=s.step;}
      e.value=s.value;
    }
  }
  e.onchange=()=>post('/setting','id='+s.id+'&value='+encodeURIComponent(
    s.kind=='switch'?(e.checked?'ON':'OFF'):e.value)).then(loadSettings);
  return e;
}
function loadSettings(){
  return fetch('/api/settings').then(r=>r.json()).then(list=>{
    document.getElementById('settings').replaceChildren(...list.map(s=>{
      const d=document.createElement('div'),l=document.createElement('label');
      d.className='status';
      l.append(s.name+(s.unit?' ('+s.unit+')':''),field(s));
      d.append(l);
      return d;
    }));
  }).catch(()=>{});
}
function set(id,v){document.getElementById(id).textContent=v;}
function refresh(){
  fetch('/api/status').then(r=>r.json()).then(d=>{
    for(const k in d){if(document.getElementById(k))set(k,d[k]);}
    document.getElementById('doorState').classList.remove('offline');
  }).catch(()=>{
    // Sans ce marquage, un controleur hors ligne afficherait indefiniment
    // les dernieres valeurs connues et passerait pour fonctionnel.
    set('doorState','HORS LIGNE');
    document.getElementById('doorState').classList.add('offline');
  });
}
setInterval(refresh,2000); refresh(); loadSettings();
</script>
</body></html>
)rawliteral";

// --- Page de mise à jour OTA ---
// L'envoi passe par XMLHttpRequest pour poser l'en-tête anti-CSRF (un
// formulaire classique ne le peut pas) et afficher la progression.
const char OTA_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang='fr'><head>
<meta charset='utf-8'><meta name='viewport' content='width=device-width, initial-scale=1'>
<title>Poulailler - Mise a jour</title>
<style>body{font-family:sans-serif;margin:16px;color:#222}button{padding:10px 20px;font-size:16px}</style>
</head><body>
<h1>Mise a jour du firmware</h1>
<p><input type='file' id='file' accept='.bin'></p>
<p><button onclick='send()'>Envoyer</button></p>
<p><progress id='bar' max='100' value='0'></progress> <span id='msg'></span></p>
<p><a href='/'>Retour</a></p>
<script>
function send(){
  const f=document.getElementById('file').files[0];
  if(!f)return;
  const msg=document.getElementById('msg'), data=new FormData();
  data.append('firmware',f);
  const x=new XMLHttpRequest();
  x.open('POST','/update');
  x.setRequestHeader('X-Coop-Request','1');
  x.upload.onprogress=e=>{document.getElementById('bar').value=e.loaded*100/e.total;};
  x.onload=()=>{msg.textContent=x.status==200?'OK, redemarrage...':'Echec : '+x.responseText;};
  x.onerror=()=>{msg.textContent='Echec reseau';};
  msg.textContent='Envoi...';
  x.send(data);
}
</script>
</body></html>
)rawliteral";

// Vrai si l'envoi en cours a passé les contrôles : l'en-tête de la requête
// est vérifié au premier morceau, les suivants sont jetés sinon.
bool otaAllowed = false;
} // namespace

WebServer WebServerManager::server(80);

// --- Initialisation du serveur web et des routes ---
void WebServerManager::init() {
    // Nécessaire pour que hasHeader() fonctionne sur ces en-têtes
    const char *headerKeys[] = {"Authorization", CSRF_HEADER};
    server.collectHeaders(headerKeys, 2);

    setupRoutes();
    server.begin();
}

// --- Tâche FreeRTOS : traitement des requêtes web et OTA ---
// Volontairement hors watchdog : un téléversement OTA est traité dans un unique
// appel à handleClient() et peut dépasser plusieurs dizaines de secondes sur une
// liaison faible. Un redémarrage en plein flashage laisserait un firmware
// incomplet, alors qu'un serveur web figé n'affecte en rien la sécurité de la
// porte, dont la boucle de contrôle est indépendante.
void WebServerManager::webServerTask(void *parameter) {
    for (;;) {
        server.handleClient();
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

// --- Définition des routes HTTP ---
void WebServerManager::setupRoutes() {
    server.on("/", HTTP_GET, []() {
        if (!isAuthenticated(server)) return;
        server.send_P(200, "text/html", INDEX_HTML);
    });

    server.on("/api/status", HTTP_GET, []() {
        if (!isAuthenticated(server)) return;

        int upper = digitalRead(config.upperLimitSwitchPinNumber);
        int lower = digitalRead(config.lowerLimitSwitchPinNumber);
        int buttonState = digitalRead(config.buttonPinNumber);

        char sunrise[6], sunset[6];
        TimeManager::formatTime(TimeManager::getSunriseMinutes(), sunrise, sizeof(sunrise));
        TimeManager::formatTime(TimeManager::getSunsetMinutes(), sunset, sizeof(sunset));

        char voltage[12] = "-", current[12] = "-", peak[12] = "-";
        if (PowerMonitor::isAvailable()) {
            snprintf(voltage, sizeof(voltage), "%.1f V", PowerMonitor::getVoltage() / 1000.0);
            snprintf(current, sizeof(current), "%d mA", PowerMonitor::getCurrent());
            snprintf(peak, sizeof(peak), "%d mA", DoorController::getPeakCurrent());
        }

        char json[512];
        snprintf(json, sizeof(json),
                 "{\"doorState\":\"%s\",\"doorPosition\":\"%s\",\"limitUpper\":\"%s\","
                 "\"limitLower\":\"%s\",\"buttonState\":\"%s\",\"wifiRssi\":\"%d\","
                 "\"uptime\":\"%llu\",\"lastEvent\":\"%s\",\"alert\":\"%s\","
                 "\"firmware\":\"%s\",\"mqtt\":\"%s\",\"sunrise\":\"%s\",\"sunset\":\"%s\","
                 "\"voltage\":\"%s\",\"current\":\"%s\",\"peakCurrent\":\"%s\"}",
                 DoorController::getIsDoorMoving() ? "MOVING" : "STOPPED",
                 DoorController::getDoorPosition(),
                 upper == LOW ? "ON" : "OFF",
                 lower == LOW ? "ON" : "OFF",
                 buttonState == LOW ? "ON" : "OFF",
                 WiFi.RSSI(),
                 (unsigned long long)(esp_timer_get_time() / 1000000),
                 DoorController::getLastEvent(),
                 DoorController::getLastAlert(),
                 FIRMWARE_VERSION,
                 MQTTManager::isConnected() ? "connecte" : "deconnecte",
                 sunrise, sunset,
                 voltage, current, peak);

        server.send(200, "application/json", json);
    });

    server.on("/cmd", HTTP_POST, []() {
        if (!isAuthenticated(server)) return;
        if (!isTrustedRequest(server)) {
            server.send(403, "text/plain", "ouvrez cette page par l'adresse IP du boitier");
            return;
        }
        String action = server.arg("action");
        DoorCommand cmd;
        if (action == "OPEN") cmd = DoorCommand::Open;
        else if (action == "CLOSE") cmd = DoorCommand::Close;
        else if (action == "STOP") cmd = DoorCommand::Stop;
        else {
            server.send(400, "text/plain", "action inconnue");
            return;
        }
        if (DoorController::requestCommand(cmd)) server.send(204);
        else server.send(503, "text/plain", "controleur occupe, reessayez");
    });

    // Envoi réglage par réglage : la liste entière ne tient pas dans un petit tampon
    server.on("/api/settings", HTTP_GET, []() {
        if (!isAuthenticated(server)) return;
        static const char *KINDS[] = {"switch", "number", "time", "select"}; // Ordre de SettingKind
        server.setContentLength(CONTENT_LENGTH_UNKNOWN);
        server.send(200, "application/json", "");
        for (int i = 0; i < Settings::COUNT; i++) {
            const SettingInfo &s = Settings::info(i);
            char value[32], json[320];
            Settings::format(i, value, sizeof(value));
            snprintf(json, sizeof(json),
                     "%c{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"value\":\"%s\",\"min\":%d,\"max\":%d,"
                     "\"step\":%d,\"unit\":\"%s\",\"options\":\"%s\"}",
                     i == 0 ? '[' : ',', s.id, s.name, KINDS[(int)s.kind], value, s.min, s.max, s.step, s.unit, s.options);
            server.sendContent(json);
        }
        server.sendContent("]");
        server.sendContent("");
    });

    server.on("/setting", HTTP_POST, []() {
        if (!isAuthenticated(server)) return;
        if (!isTrustedRequest(server)) {
            server.send(403, "text/plain", "ouvrez cette page par l'adresse IP du boitier");
            return;
        }
        const char *error = Settings::apply(server.arg("id").c_str(), server.arg("value").c_str());
        if (error == nullptr) server.send(204);
        else server.send(400, "text/plain", error);
    });

    server.on("/update", HTTP_GET, []() {
        if (!isAuthenticated(server)) return;
        server.send_P(200, "text/html", OTA_HTML);
    });

    // Le corps est traité morceau par morceau (second gestionnaire) avant
    // l'appel du premier : les contrôles sont donc faits dès le début de
    // l'envoi, puis répétés à la fin pour produire la réponse et compter un
    // éventuel mauvais mot de passe.
    server.on("/update", HTTP_POST, []() {
        if (!isAuthenticated(server)) return;
        if (!isTrustedRequest(server)) {
            server.send(403, "text/plain", "Requete refusee");
            return;
        }
        // isFinished() plutôt que !hasError() : une requête sans fichier, après
        // un envoi interrompu, ne doit pas déclencher de redémarrage.
        if (!otaAllowed || !Update.isFinished()) {
            server.send(500, "text/plain", Update.errorString());
            return;
        }
        server.sendHeader("Connection", "close");
        server.send(200, "text/plain", "OK");
        // Porte arrêtée avant le redémarrage : un reset en mouvement laisserait
        // le moteur sans surveillance le temps du démarrage.
        DoorController::requestCommand(DoorCommand::Stop);
        vTaskDelay(pdMS_TO_TICKS(1000));
        ESP.restart();
    }, []() {
        HTTPUpload &upload = server.upload();
        if (upload.status == UPLOAD_FILE_START) {
            otaAllowed = !LoginGuard::isLocked(server.client().remoteIP(), millis()) &&
                         server.authenticate(www_username, www_password) &&
                         isTrustedRequest(server);
            if (otaAllowed && !Update.begin(UPDATE_SIZE_UNKNOWN)) {
                Serial.printf("OTA refusee : %s\n", Update.errorString());
                otaAllowed = false;
            }
        } else if (!otaAllowed) {
            return;
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                Serial.printf("OTA erreur d'ecriture : %s\n", Update.errorString());
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            // true : accepte une taille inconnue à l'avance, vérifie l'image
            if (Update.end(true)) {
                Serial.printf("OTA terminee : %u octets\n", upload.totalSize);
            } else {
                Serial.printf("OTA echouee : %s\n", Update.errorString());
            }
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            Update.abort();
        }
    });
}
