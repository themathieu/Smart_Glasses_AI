#ifndef JSON_HELPERS_H
#define JSON_HELPERS_H

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include "mbedtls/base64.h"

// =====================================================================
//  UTILITY BASE64 / JSON / HTTP STREAM IN PSRAM (Zero librerie esterne)
// =====================================================================

// Codifica dati binari in Base64 direttamente in PSRAM
inline char* base64EncodePSRAM(const uint8_t* src, size_t srcLen, size_t* outLen = nullptr) {
    size_t reqLen = 0;
    mbedtls_base64_encode(nullptr, 0, &reqLen, src, srcLen);

    char* dst = (char*)ps_malloc(reqLen + 1);
    if (!dst) return nullptr;

    size_t actualLen = 0;
    if (mbedtls_base64_encode((unsigned char*)dst, reqLen, &actualLen, src, srcLen) != 0) {
        free(dst);
        return nullptr;
    }
    dst[actualLen] = '\0';
    if (outLen) *outLen = actualLen;
    return dst;
}

// Decodifica stringa Base64 in dati binari direttamente in PSRAM
inline uint8_t* base64DecodePSRAM(const char* src, size_t srcLen, size_t* outLen) {
    size_t maxOutLen = (srcLen / 4) * 3 + 4;
    uint8_t* dst = (uint8_t*)ps_malloc(maxOutLen);
    if (!dst) return nullptr;

    size_t actualLen = 0;
    int ret = mbedtls_base64_decode(dst, maxOutLen, &actualLen, (const unsigned char*)src, srcLen);
    if (ret != 0) {
        free(dst);
        return nullptr;
    }
    *outLen = actualLen;
    return dst;
}

// Esegue l'escape di una stringa per inserirla in un campo JSON valido
inline String jsonEscape(const String& input) {
    String out;
    out.reserve(input.length() + 16);
    for (size_t i = 0; i < input.length(); i++) {
        char c = input[i];
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if ((uint8_t)c >= 0x20) out += c;
                break;
        }
    }
    return out;
}

// Cerca una chiave JSON (es. "data") e restituisce puntatore e lunghezza del valore stringa
// (senza fare copie: ideale per payload Base64 molto grandi)
inline bool findJsonStringSpan(const char* json, const char* key, const char** outStart, size_t* outLen) {
    if (!json || !key) return false;

    String pattern = String("\"") + key + "\"";
    const char* p = strstr(json, pattern.c_str());
    if (!p) return false;

    p += pattern.length();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '"') return false;
    p++; // Inizio contenuto stringa

    const char* start = p;
    while (*p != '\0') {
        if (*p == '\\' && *(p + 1) != '\0') {
            p += 2;
            continue;
        }
        if (*p == '"') {
            *outStart = start;
            *outLen = (size_t)(p - start);
            return true;
        }
        p++;
    }
    return false;
}

// Converte 4 cifre esadecimali \uXXXX in UTF-8 e le appende alla stringa
inline void appendUtf8FromHex(String& out, const char* hex4) {
    uint16_t cp = 0;
    for (int i = 0; i < 4; i++) {
        char c = hex4[i];
        uint8_t v = 0;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = 10 + (c - 'a');
        else if (c >= 'A' && c <= 'F') v = 10 + (c - 'A');
        else return;
        cp = (cp << 4) | v;
    }

    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

// Estrae e decodifica una stringa JSON (es. "text") gestendo escape e accenti \uXXXX
inline String extractJsonStringValue(const char* json, const char* key) {
    const char* start = nullptr;
    size_t len = 0;
    if (!findJsonStringSpan(json, key, &start, &len)) return "";

    String result;
    result.reserve(len);
    for (size_t i = 0; i < len; i++) {
        if (start[i] == '\\' && i + 1 < len) {
            char next = start[i + 1];
            if      (next == '"')  { result += '"';  i++; }
            else if (next == '\\') { result += '\\'; i++; }
            else if (next == '/')  { result += '/';  i++; }
            else if (next == 'n')  { result += ' ';  i++; }
            else if (next == 'r')  { i++; }
            else if (next == 't')  { result += ' ';  i++; }
            else if (next == 'u' && i + 5 < len) {
                appendUtf8FromHex(result, start + i + 2);
                i += 5;
            } else {
                result += next;
                i++;
            }
        } else {
            result += start[i];
        }
    }
    result.trim();
    return result;
}

// Estrae un valore intero JSON (sia come numero puro 16000 che come stringa "16000")
inline long extractJsonIntValue(const char* json, const char* key, long defaultValue = 0) {
    if (!json || !key) return defaultValue;

    String pattern = String("\"") + key + "\"";
    const char* p = strstr(json, pattern.c_str());
    if (!p) return defaultValue;

    p += pattern.length();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return defaultValue;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;

    if (*p == '"') p++; // Salta eventuale apice iniziale

    char* endPtr = nullptr;
    long val = strtol(p, &endPtr, 10);
    if (endPtr != p) {
        return val;
    }
    return defaultValue;
}

// Stream personalizzato che scrive direttamente in PSRAM, così HTTPClient::writeToStream()
// gestisce automaticamente sia Content-Length che Transfer-Encoding: chunked!
class PsramBufferStream : public Stream {
public:
    char*  data     = nullptr;
    size_t length   = 0;
    size_t capacity = 0;
    size_t maxLimit = 2048 * 1024; // Limite di sicurezza 2 MB

    bool begin(size_t initialCap = 32768) {
        capacity = initialCap;
        data = (char*)ps_malloc(capacity);
        length = 0;
        if (data) data[0] = '\0';
        return data != nullptr;
    }

    size_t write(uint8_t b) override {
        return write(&b, 1);
    }

    size_t write(const uint8_t* buffer, size_t size) override {
        if (!data || size == 0) return 0;
        if (length + size + 1 > capacity) {
            size_t newCap = max(capacity * 2, length + size + 16384);
            if (newCap > maxLimit) return 0;
            char* newBuf = (char*)ps_realloc(data, newCap);
            if (!newBuf) return 0;
            data = newBuf;
            capacity = newCap;
        }
        memcpy(data + length, buffer, size);
        length += size;
        data[length] = '\0';
        return size;
    }

    int available() override { return 0; }
    int read() override      { return -1; }
    int peek() override      { return -1; }

    void release() {
        if (data) {
            free(data);
            data = nullptr;
        }
        length = 0;
        capacity = 0;
    }
};

// Legge una riga terminata da '\n' dal socket con timeout esplicito
inline String readLineWithTimeout(WiFiClient& client, unsigned long timeoutMs) {
    String line;
    unsigned long start = millis();
    while (millis() - start < timeoutMs) {
        while (client.available() > 0) {
            int c = client.read();
            if (c < 0) break;
            if (c == '\n') return line;
            if (c != '\r') line += (char)c;
        }
        if (!client.connected()) break;
        delay(2);
    }
    return line;
}

// Apre una connessione TLS verificando il DNS in caso di errore
inline bool connectTlsWithDiagnostics(WiFiClientSecure& client, const char* host, uint16_t port) {
    client.setInsecure();
    client.setTimeout(45);
    if (client.connect(host, port)) return true;

    Serial.printf("[HTTPS] Connessione TLS a %s fallita!\n", host);
    IPAddress ip;
    if (!WiFi.hostByName(host, ip)) {
        Serial.println("[NET] ERRORE DNS: impossibile risolvere l'host.");
    } else {
        Serial.printf("[NET] DNS OK (%s), porta %u non raggiungibile.\n", ip.toString().c_str(), port);
    }
    return false;
}

// Invia header HTTP/1.1 e corpo tramite buffer SRAM da 2 KB per evitare problemi DMA su PSRAM
inline bool writeHttpPostPayload(WiFiClient& client, const char* host, const String& path,
                                 const char* body, size_t bodyLen,
                                 const char* contentType, const char* extraHeader) {
    String headers = "POST " + path + " HTTP/1.1\r\n"
                     "Host: " + String(host) + "\r\n"
                     "Content-Type: " + String(contentType ? contentType : "application/json") + "\r\n"
                     "Content-Length: " + String(bodyLen) + "\r\n";
    if (extraHeader && extraHeader[0] != '\0') {
        headers += String(extraHeader);
        if (!headers.endsWith("\r\n")) headers += "\r\n";
    }
    headers += "Connection: close\r\n\r\n";
    client.print(headers);

    size_t sent = 0;
    uint8_t sramChunk[2048];
    while (sent < bodyLen) {
        size_t chunk = min(sizeof(sramChunk), bodyLen - sent);
        memcpy(sramChunk, body + sent, chunk);

        size_t w = client.write(sramChunk, chunk);
        if (w == 0 || w > chunk) {
            delay(20);
            w = client.write(sramChunk, chunk);
            if (w == 0 || w > chunk) {
                Serial.printf("[HTTP] Invio interrotto a %u / %u byte (w=%u)!\n", sent, bodyLen, (unsigned)w);
                return false;
            }
        }
        sent += w;
        delay(2);
    }
    return true;
}

// Alias per compatibilità con il codice cloud HTTPS esistente
inline bool writeHttpsPostPayload(WiFiClientSecure& client, const char* host, const String& path,
                                  const char* body, size_t bodyLen,
                                  const char* contentType, const char* extraHeader) {
    return writeHttpPostPayload(client, host, path, body, bodyLen, contentType, extraHeader);
}

// Attende la risposta e legge Status Line + Header HTTP (Transfer-Encoding / Content-Length)
inline bool readHttpResponseHeaders(WiFiClient& client, int& outHttpCode,
                                    bool& outIsChunked, long& outContentLength) {
    unsigned long waitStart = millis();
    while (client.available() == 0 && client.peek() < 0 && client.connected() && (millis() - waitStart < 45000)) {
        delay(15);
    }
    if (client.available() == 0 && client.peek() < 0) {
        Serial.printf("[HTTPS] Nessuna risposta dopo %lu ms (connected=%d).\n",
                      millis() - waitStart, client.connected() ? 1 : 0);
        return false;
    }

    String statusLine = readLineWithTimeout(client, 15000);
    int sp1 = statusLine.indexOf(' ');
    if (sp1 > 0) {
        outHttpCode = statusLine.substring(sp1 + 1).toInt();
    }

    outIsChunked = false;
    outContentLength = -1;
    while (client.connected() || client.available()) {
        String h = readLineWithTimeout(client, 10000);
        if (h.length() == 0) break;
        h.toLowerCase();
        if (h.startsWith("transfer-encoding:") && h.indexOf("chunked") >= 0) {
            outIsChunked = true;
        } else if (h.startsWith("content-length:")) {
            outContentLength = h.substring(15).toInt();
        }
    }
    return true;
}

// Legge fino a maxBytes (o fino a chiusura se maxBytes == SIZE_MAX) nello stream PSRAM
inline void readClientBytesToStream(WiFiClient& client, PsramBufferStream& stream,
                                    size_t maxBytes, unsigned long timeoutMs = 15000) {
    uint8_t tmp[1024];
    size_t readTotal = 0;
    unsigned long lastByte = millis();

    while (readTotal < maxBytes && (millis() - lastByte < timeoutMs)) {
        int avail = client.available();
        if (avail > 0) {
            size_t toRead = min((size_t)avail, min(sizeof(tmp), maxBytes - readTotal));
            int r = client.readBytes(tmp, toRead);
            if (r > 0) {
                stream.write(tmp, r);
                readTotal += r;
                lastByte = millis();
            }
        } else if (!client.connected()) {
            break;
        } else {
            delay(2);
        }
    }
}

// Decodifica un corpo HTTP Transfer-Encoding: chunked direttamente in PSRAM
inline void readChunkedResponseBody(WiFiClient& client, PsramBufferStream& stream) {
    while (client.connected() || client.available()) {
        String sizeLine = readLineWithTimeout(client, 15000);
        sizeLine.trim();
        if (sizeLine.length() == 0) {
            if (!client.connected() && !client.available()) break;
            continue;
        }
        int semi = sizeLine.indexOf(';');
        if (semi >= 0) sizeLine = sizeLine.substring(0, semi);
        size_t chunkLen = (size_t)strtoul(sizeLine.c_str(), nullptr, 16);
        if (chunkLen == 0) break;

        readClientBytesToStream(client, stream, chunkLen);
    }
}

// Esegue una POST HTTPS a blocchi sicura sui payload grandi e salva la risposta in PSRAM.
inline bool postHttpsChunked(const char* host, const String& path, const char* body, size_t bodyLen,
                             int& outHttpCode, char** outRespBuf, size_t& outRespLen,
                             const char* extraHeader = nullptr,
                             const char* contentType = "application/json") {
    outHttpCode = 0;
    *outRespBuf = nullptr;
    outRespLen  = 0;

    WiFiClientSecure client;
    unsigned long tStart = millis();
    if (!connectTlsWithDiagnostics(client, host, 443)) {
        return false;
    }

    if (!writeHttpPostPayload(client, host, path, body, bodyLen, contentType, extraHeader)) {
        client.stop();
        return false;
    }

    Serial.printf("[HTTPS] Inviati %u B in %lu ms. Attendo risposta AI...\n",
                  bodyLen, millis() - tStart);

    bool isChunked = false;
    long contentLength = -1;
    if (!readHttpResponseHeaders(client, outHttpCode, isChunked, contentLength)) {
        client.stop();
        return false;
    }

    PsramBufferStream psramStream;
    size_t initCap = (contentLength > 0) ? (size_t)contentLength + 1 : 32768;
    if (!psramStream.begin(initCap)) {
        client.stop();
        return false;
    }

    if (isChunked) {
        readChunkedResponseBody(client, psramStream);
    } else {
        size_t limit = (contentLength > 0) ? (size_t)contentLength : SIZE_MAX;
        readClientBytesToStream(client, psramStream, limit);
    }

    client.stop();
    outRespLen  = psramStream.length;
    *outRespBuf = psramStream.data;
    Serial.printf("[HTTPS] Risposta HTTP %d ricevuta (%u KB in %lu ms)\n",
                  outHttpCode, outRespLen / 1024, millis() - tStart);
    return (*outRespBuf != nullptr);
}

// Esegue una POST HTTP standard in rete locale (LAN) ad altissima velocità (senza overhead crittografico TLS)
inline bool postHttpPlain(const char* host, uint16_t port, const String& path,
                          const char* body, size_t bodyLen,
                          int& outHttpCode, char** outRespBuf, size_t& outRespLen,
                          const char* extraHeader = nullptr,
                          const char* contentType = "application/json") {
    outHttpCode = 0;
    *outRespBuf = nullptr;
    outRespLen  = 0;

    WiFiClient client;
    unsigned long tStart = millis();
    client.setTimeout(15);
    if (!client.connect(host, port)) {
        Serial.printf("[HTTP LAN] Impossibile connettersi al server locale %s:%u\n", host, port);
        return false;
    }

    if (!writeHttpPostPayload(client, host, path, body, bodyLen, contentType, extraHeader)) {
        client.stop();
        return false;
    }

    Serial.printf("[HTTP LAN] Inviati %u B in %lu ms. Attendo risposta server locale...\n",
                  bodyLen, millis() - tStart);

    bool isChunked = false;
    long contentLength = -1;
    if (!readHttpResponseHeaders(client, outHttpCode, isChunked, contentLength)) {
        client.stop();
        return false;
    }

    PsramBufferStream psramStream;
    size_t initCap = (contentLength > 0) ? (size_t)contentLength + 1 : 32768;
    if (!psramStream.begin(initCap)) {
        client.stop();
        return false;
    }

    if (isChunked) {
        readChunkedResponseBody(client, psramStream);
    } else {
        size_t limit = (contentLength > 0) ? (size_t)contentLength : SIZE_MAX;
        readClientBytesToStream(client, psramStream, limit);
    }

    client.stop();
    outRespLen  = psramStream.length;
    *outRespBuf = psramStream.data;
    Serial.printf("[HTTP LAN] Risposta HTTP %d ricevuta (%u KB in %lu ms)\n",
                  outHttpCode, outRespLen / 1024, millis() - tStart);
    return (*outRespBuf != nullptr);
}

#endif
