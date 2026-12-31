// Serveur web réduit : request() appelle la route comme le ferait une requête HTTP
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include <map>
#define PROGMEM
#define CONTENT_LENGTH_UNKNOWN ((size_t)-1)
enum HTTPMethod { HTTP_GET, HTTP_POST };
enum HTTPUploadStatus { UPLOAD_FILE_START, UPLOAD_FILE_WRITE, UPLOAD_FILE_END, UPLOAD_FILE_ABORTED };
struct HTTPUpload { HTTPUploadStatus status; size_t currentSize, totalSize; uint8_t buf[1]; };
struct IPAddress {
    bool fromString(const String &s) { int a, b, c, d; char x; return sscanf(s.c_str(), "%d.%d.%d.%d%c", &a, &b, &c, &d, &x) == 4; }
};
class WebServer {
public:
    typedef std::function<void()> Handler;
    struct Client { uint32_t remoteIP() { return 1; } };
    WebServer(int) {}
    void on(const char *path, HTTPMethod m, Handler h, Handler = nullptr) { routes[{path, m}] = h; }
    void collectHeaders(const char **, int) {}
    void begin() {}
    void handleClient() {}
    Client client() { return {}; }
    bool authenticate(const char *, const char *) { return goodPassword; }
    void requestAuthentication() { status = 401; }
    bool hasHeader(const char *name) { return !strcmp(name, "Authorization") || csrfHeader; }
    String hostHeader() { return host; }
    bool hasArg(const char *name) { return args.count(name); }
    String arg(const char *name) { return args.count(name) ? String(args[name]) : String(""); }
    void setContentLength(size_t) {}
    void send(int code, const char * = "", const char *text = "") { status = code; body = text; }
    void send_P(int code, const char *, const char *text) { status = code; body = text; }
    void sendContent(const char *text) { body += text; }
    void sendHeader(const char *, const char *) {}
    HTTPUpload &upload() { static HTTPUpload u; return u; }

    int request(const char *path, HTTPMethod m, std::map<std::string, std::string> a = {}) {
        args = a; status = 0; body = "";
        routes.at({path, m})();
        return status;
    }
    bool goodPassword = true, csrfHeader = true;
    String host = "192.168.1.20";
    int status = 0;
    std::string body;

private:
    std::map<std::pair<std::string, HTTPMethod>, Handler> routes;
    std::map<std::string, std::string> args;
};
