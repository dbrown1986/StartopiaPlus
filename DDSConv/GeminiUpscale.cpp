// GeminiUpscale.cpp - upscales a texture with the Gemini API (WinHTTP).
// Reads AGENTS.md and the API key from the folder with DDSConv.exe.

#undef UNICODE
#undef _UNICODE
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <winhttp.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "GeminiUpscale.h"

// Only declarations; the implementation is built once in DDSConvCore.cpp.
#include "stb_image_write.h"

#if defined(_MSC_VER)
#pragma comment(lib, "winhttp.lib")
#endif

namespace {

const wchar_t* kApiHost = L"generativelanguage.googleapis.com";
const char* kDefaultInstructions =
    "You are upscaling a texture from the game Startopia (2001).\n"
    "Upscale the supplied image to 2048 x 2048 pixels.\n"
    "Keep the same content, layout, colours, shapes and details as the input image.\n"
    "Only make the image sharper and cleaner. Do not redraw or redesign it.\n"
    "Do not add borders, frames, watermarks, text, captions, logos or new objects.\n"
    "Do not crop, rotate, mirror or change the aspect ratio.\n"
    "Keep flat areas flat and keep hard edges hard. This is a game texture.\n"
    "Return only the upscaled image.";

std::string Trim(const std::string& text)
{
    size_t start = 0;
    size_t end = text.size();
    while (start < end && (text[start] == ' ' || text[start] == '\t'
            || text[start] == '\r' || text[start] == '\n')) {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t'
            || text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return text.substr(start, end - start);
}

bool ReadWholeFile(const std::string& path, std::string& out)
{
    out.clear();
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path.c_str(), "rb") != 0) file = nullptr;
#else
    file = fopen(path.c_str(), "rb");
#endif
    if (!file) return false;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), file)) > 0) {
        out.append(buf, n);
    }
    fclose(file);
    return true;
}

std::string Base64Encode(const unsigned char* data, size_t len)
{
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        unsigned int v = static_cast<unsigned int>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<unsigned int>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<unsigned int>(data[i + 2]);
        out += table[(v >> 18) & 63u];
        out += table[(v >> 12) & 63u];
        out += (i + 1 < len) ? table[(v >> 6) & 63u] : '=';
        out += (i + 2 < len) ? table[v & 63u] : '=';
    }
    return out;
}

int Base64Value(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

bool Base64Decode(const std::string& text, std::vector<unsigned char>& out)
{
    out.clear();
    out.reserve((text.size() / 4) * 3);
    unsigned int value = 0;
    int bits = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '=') break;
        int v = Base64Value(c);
        if (v < 0) {
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t') continue;
            return false;
        }
        value = (value << 6) | static_cast<unsigned int>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((value >> bits) & 0xFFu));
        }
    }
    return !out.empty();
}

std::string JsonEscape(const std::string& text)
{
    std::string out;
    out.reserve(text.size() + 16);
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                out += buf;
            }
            else {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    return out;
}

// Finds "key" : "value" in a JSON text and reads the string value.
bool FindJsonString(const std::string& json, size_t from, const char* key, std::string& value)
{
    value.clear();
    std::string pattern = std::string("\"") + key + "\"";
    size_t pos = json.find(pattern, from);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + pattern.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t'
            || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    if (pos >= json.size() || json[pos] != '"') return false;
    ++pos;
    std::string out;
    while (pos < json.size()) {
        char c = json[pos++];
        if (c == '"') {
            value.swap(out);
            return true;
        }
        if (c != '\\') {
            out += c;
            continue;
        }
        if (pos >= json.size()) break;
        char esc = json[pos++];
        switch (esc) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
            unsigned int code = 0;
            for (int i = 0; i < 4 && pos < json.size(); ++i) {
                char h = json[pos++];
                code <<= 4;
                if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
                else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
                else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
            }
            if (code < 0x80u) {
                out += static_cast<char>(code);
            }
            else if (code < 0x800u) {
                out += static_cast<char>(0xC0u | (code >> 6));
                out += static_cast<char>(0x80u | (code & 0x3Fu));
            }
            else {
                out += static_cast<char>(0xE0u | (code >> 12));
                out += static_cast<char>(0x80u | ((code >> 6) & 0x3Fu));
                out += static_cast<char>(0x80u | (code & 0x3Fu));
            }
            break;
        }
        default: out += esc; break;
        }
    }
    return false;
}

std::string JsonErrorText(const std::string& json)
{
    std::string message;
    size_t errPos = json.find("\"error\"");
    if (errPos != std::string::npos) {
        FindJsonString(json, errPos, "message", message);
    }
    if (message.empty()) {
        FindJsonString(json, 0, "message", message);
    }
    return Trim(message);
}

std::string JsonBlockedReason(const std::string& json)
{
    std::string reason;
    size_t pos = json.find("\"promptFeedback\"");
    if (pos != std::string::npos) {
        FindJsonString(json, pos, "blockReason", reason);
    }
    return Trim(reason);
}

// Reads the first inline image (base64 "data" and "mimeType") from the response.
bool ExtractImageFromResponse(const std::string& json, GeminiUpscaleResult* result)
{
    size_t searchFrom = 0;
    while (searchFrom < json.size()) {
        size_t pos = json.find("\"inlineData\"", searchFrom);
        size_t posAlt = json.find("\"inline_data\"", searchFrom);
        if (pos == std::string::npos || (posAlt != std::string::npos && posAlt < pos)) pos = posAlt;
        if (pos == std::string::npos) break;

        size_t next = json.find("\"inlineData\"", pos + 1);
        size_t nextAlt = json.find("\"inline_data\"", pos + 1);
        if (next == std::string::npos || (nextAlt != std::string::npos && nextAlt < next)) next = nextAlt;
        if (next == std::string::npos) next = json.size();

        std::string chunk = json.substr(pos, next - pos);
        std::string data;
        std::string mime;
        if (FindJsonString(chunk, 0, "data", data)) {
            if (!FindJsonString(chunk, 0, "mimeType", mime)) {
                FindJsonString(chunk, 0, "mime_type", mime);
            }
            std::vector<unsigned char> bytes;
            if (Base64Decode(data, bytes)) {
                result->imageBytes.swap(bytes);
                result->mimeType = mime.empty() ? "image/png" : mime;
                return true;
            }
        }
        searchFrom = next;
    }
    return false;
}

std::string AspectRatioFor(int width, int height)
{
    struct Ratio { int w; int h; const char* label; };
    static const Ratio kRatios[] = {
        { 1, 1, "1:1" }, { 2, 3, "2:3" }, { 3, 2, "3:2" }, { 3, 4, "3:4" },
        { 4, 3, "4:3" }, { 4, 5, "4:5" }, { 5, 4, "5:4" }, { 9, 16, "9:16" },
        { 16, 9, "16:9" }, { 21, 9, "21:9" }
    };
    if (width <= 0 || height <= 0) return "1:1";
    double target = static_cast<double>(width) / static_cast<double>(height);
    const char* best = "1:1";
    double bestDiff = 1e9;
    for (size_t i = 0; i < sizeof(kRatios) / sizeof(kRatios[0]); ++i) {
        double ratio = static_cast<double>(kRatios[i].w) / static_cast<double>(kRatios[i].h);
        double diff = target > ratio ? target / ratio : ratio / target;
        if (diff < bestDiff) {
            bestDiff = diff;
            best = kRatios[i].label;
        }
    }
    return best;
}

std::string BuildRequestBody(const std::string& prompt, const std::string& imageBase64,
                             const std::string& mimeType, int srcWidth, int srcHeight,
                             bool includeImageConfig)
{
    std::string body;
    body.reserve(prompt.size() + imageBase64.size() + 512);
    body += "{\"contents\":[{\"role\":\"user\",\"parts\":[";
    body += "{\"text\":\"" + JsonEscape(prompt) + "\"},";
    body += "{\"inlineData\":{\"mimeType\":\"" + mimeType + "\",\"data\":\"" + imageBase64 + "\"}}";
    body += "]}],\"generationConfig\":{\"responseModalities\":[\"IMAGE\"]";
    if (includeImageConfig) {
        body += ",\"imageConfig\":{\"aspectRatio\":\"" + AspectRatioFor(srcWidth, srcHeight)
            + "\",\"imageSize\":\"2K\"}";
    }
    body += "}}";
    return body;
}

std::wstring Widen(const std::string& text)
{
    if (text.empty()) return std::wstring();
    int count = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    if (count <= 0) return std::wstring();
    std::wstring wide(static_cast<size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &wide[0], count);
    return wide;
}

struct HttpResult {
    int status = 0;
    std::string body;
    std::string error;
};

bool HttpPostJson(const std::wstring& path, const std::string& apiKey, const std::string& body,
                  HttpResult& result)
{
    result = HttpResult();
    if (body.size() > 24u * 1024u * 1024u) {
        result.error = "the upscale request is too large for the Gemini API";
        return false;
    }

    HINTERNET session = WinHttpOpen(L"DDSConv/1.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        session = WinHttpOpen(L"DDSConv/1.2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!session) {
        result.error = "WinHTTP could not start (error " + std::to_string(GetLastError()) + ")";
        return false;
    }
    WinHttpSetTimeouts(session, 30000, 60000, 60000, 300000);

    HINTERNET connect = WinHttpConnect(session, kApiHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!connect) {
        result.error = "could not connect to generativelanguage.googleapis.com (error "
            + std::to_string(GetLastError()) + ")";
        WinHttpCloseHandle(session);
        return false;
    }

    HINTERNET request = WinHttpOpenRequest(connect, L"POST", path.c_str(), nullptr,
        WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!request) {
        result.error = "could not create the HTTPS request (error "
            + std::to_string(GetLastError()) + ")";
        WinHttpCloseHandle(connect);
        WinHttpCloseHandle(session);
        return false;
    }

    std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: "
        + Widen(apiKey) + L"\r\n";
    BOOL ok = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(headers.size()),
        const_cast<char*>(body.data()), static_cast<DWORD>(body.size()),
        static_cast<DWORD>(body.size()), 0);
    if (!ok) {
        result.error = "could not send the request to Gemini (error "
            + std::to_string(GetLastError()) + ")";
    }
    else if (!WinHttpReceiveResponse(request, nullptr)) {
        result.error = "no answer from Gemini (error " + std::to_string(GetLastError()) + ")";
    }
    if (result.error.empty()) {
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        if (!WinHttpQueryHeaders(request,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX)) {
            result.error = "could not read the Gemini HTTP status (error "
                + std::to_string(GetLastError()) + ")";
        }
        else {
            result.status = static_cast<int>(status);
        }
    }
    if (result.error.empty()) {
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available)) {
                result.error = "the Gemini response was cut off (error "
                    + std::to_string(GetLastError()) + ")";
                break;
            }
            if (available == 0) break;
            std::string chunk(static_cast<size_t>(available), '\0');
            DWORD read = 0;
            if (!WinHttpReadData(request, &chunk[0], available, &read)) {
                result.error = "could not read the Gemini response (error "
                    + std::to_string(GetLastError()) + ")";
                break;
            }
            if (read == 0) break;
            chunk.resize(static_cast<size_t>(read));
            result.body += chunk;
            if (result.body.size() > 64u * 1024u * 1024u) {
                result.error = "the Gemini response is too large";
                break;
            }
        }
    }

    WinHttpCloseHandle(request);
    WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    return result.error.empty();
}

bool MentionsConfigField(const std::string& text)
{
    return text.find("imageConfig") != std::string::npos
        || text.find("image_config") != std::string::npos
        || text.find("imageSize") != std::string::npos
        || text.find("image_size") != std::string::npos
        || text.find("Unknown name") != std::string::npos;
}

bool IsModelError(int status, const std::string& text)
{
    if (status == 404) return true;
    return text.find("is not found") != std::string::npos
        || text.find("not supported for generateContent") != std::string::npos;
}

// Quota, rate limit or billing problem for this model. Another model may still
// work, so the caller tries the next model in the list.
bool IsQuotaError(int status, const std::string& text)
{
    if (status == 429 || status == 403) return true;
    return text.find("exceeded your current quota") != std::string::npos
        || text.find("RESOURCE_EXHAUSTED") != std::string::npos;
}

std::vector<std::string> LoadGeminiModels()
{
    std::vector<std::string> models;
    std::string custom;
    std::string dir = GeminiExeDir();
    if (!dir.empty()) {
        std::string text;
        if (ReadWholeFile(dir + "\\gemini_model.txt", text)) {
            size_t end = text.find_first_of("\r\n");
            custom = Trim(end == std::string::npos ? text : text.substr(0, end));
        }
    }
    if (!custom.empty()) {
        models.push_back(custom);
        return models;
    }
    // Flash first: it is the model that usually has a free-tier quota.
    models.push_back("gemini-2.5-flash-image");
    models.push_back("gemini-2.5-flash-image-preview");
    models.push_back("gemini-3-pro-image");
    models.push_back("gemini-3-pro-image-preview");
    return models;
}

void PngWriteCallback(void* context, void* data, int size)
{
    std::vector<unsigned char>* out = static_cast<std::vector<unsigned char>*>(context);
    if (!out || !data || size <= 0) return;
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    out->insert(out->end(), bytes, bytes + size);
}

} // namespace

std::string GeminiExeDir()
{
    char path[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return "";
    std::string full(path, len);
    size_t pos = full.find_last_of("\\/");
    return (pos == std::string::npos) ? "" : full.substr(0, pos);
}

const char* DefaultUpscaleInstructions()
{
    return kDefaultInstructions;
}

std::string LoadUpscaleInstructions()
{
    std::string dir = GeminiExeDir();
    if (!dir.empty()) {
        std::string text;
        if (ReadWholeFile(dir + "\\AGENTS.md", text)) {
            text = Trim(text);
            if (!text.empty()) return text;
        }
    }
    return kDefaultInstructions;
}

std::string LoadGeminiApiKey()
{
    std::string dir = GeminiExeDir();
    if (!dir.empty()) {
        std::string text;
        if (ReadWholeFile(dir + "\\gemini_key.txt", text)) {
            text = Trim(text);
            if (!text.empty()) return text;
        }
    }
    char envValue[512] = { 0 };
    DWORD len = GetEnvironmentVariableA("GEMINI_API_KEY", envValue,
        static_cast<DWORD>(sizeof(envValue)));
    if (len > 0 && len < sizeof(envValue)) {
        std::string key = Trim(std::string(envValue, len));
        if (!key.empty()) return key;
    }
    return "";
}

bool SaveGeminiApiKey(const std::string& key)
{
    std::string dir = GeminiExeDir();
    if (dir.empty()) return false;
    std::string path = dir + "\\gemini_key.txt";
    std::string trimmed = Trim(key);
    if (trimmed.empty()) {
        DeleteFileA(path.c_str());
        return true;
    }
    FILE* file = nullptr;
#if defined(_MSC_VER)
    if (fopen_s(&file, path.c_str(), "wb") != 0) file = nullptr;
#else
    file = fopen(path.c_str(), "wb");
#endif
    if (!file) return false;
    size_t written = fwrite(trimmed.c_str(), 1, trimmed.size(), file);
    fclose(file);
    return written == trimmed.size();
}

bool EncodePngRgba(const unsigned char* rgba, int width, int height,
                   std::vector<unsigned char>& pngBytes)
{
    pngBytes.clear();
    if (!rgba || width <= 0 || height <= 0) return false;
    int ok = stbi_write_png_to_func(PngWriteCallback, &pngBytes, width, height, 4, rgba,
                                    width * 4);
    return ok != 0 && !pngBytes.empty();
}

bool UpscaleImageWithGemini(const unsigned char* pngBytes, size_t pngSize,
                            int srcWidth, int srcHeight, const std::string& apiKey,
                            const std::string& prompt, GeminiUpscaleResult* result)
{
    if (!result) return false;
    *result = GeminiUpscaleResult();
    if (!pngBytes || pngSize == 0) {
        result->error = "no image data to send to Gemini";
        return false;
    }
    if (apiKey.empty()) {
        result->error = "no Gemini API key was entered";
        return false;
    }
    if (pngSize > 14u * 1024u * 1024u) {
        result->error = "the input image is too large to send to Gemini (about 14 MB maximum)";
        return false;
    }

    std::string imageBase64 = Base64Encode(pngBytes, pngSize);
    std::string usedPrompt = prompt.empty() ? kDefaultInstructions : prompt;

    std::vector<std::string> models = LoadGeminiModels();
    std::string lastError;
    std::string quotaError;
    for (size_t m = 0; m < models.size(); ++m) {
        const std::string& model = models[m];
        for (int pass = 0; pass < 2; ++pass) {
            const bool includeImageConfig = (pass == 0);
            std::string body = BuildRequestBody(usedPrompt, imageBase64, "image/png",
                                                srcWidth, srcHeight, includeImageConfig);
            std::wstring path = Widen("/v1beta/models/" + model + ":generateContent");

            HttpResult http;
            if (!HttpPostJson(path, apiKey, body, http)) {
                result->error = http.error;
                return false;
            }

            if (http.status == 200) {
                if (ExtractImageFromResponse(http.body, result)) {
                    result->model = model;
                    result->success = true;
                    result->error.clear();
                    return true;
                }
                std::string blocked = JsonBlockedReason(http.body);
                if (!blocked.empty()) {
                    result->error = "Gemini blocked the request: " + blocked;
                }
                else {
                    std::string message = JsonErrorText(http.body);
                    result->error = "Gemini did not return an image"
                        + (message.empty() ? std::string() : (": " + message));
                }
                return false;
            }

            std::string message = JsonErrorText(http.body);
            if (message.empty()) message = "HTTP status " + std::to_string(http.status);

            if (pass == 0 && http.status == 400 && MentionsConfigField(message)) {
                // This model may not support imageConfig / imageSize. Try again without it.
                lastError = model + ": " + message;
                continue;
            }
            if (IsQuotaError(http.status, message)) {
                // This model has no quota for this key. Try the next model.
                lastError = model + ": HTTP " + std::to_string(http.status) + ": " + message;
                if (quotaError.empty()) quotaError = lastError;
                break;
            }
            if (IsModelError(http.status, message)) {
                lastError = model + ": " + message;
                break;
            }

            result->error = "Gemini request failed (HTTP " + std::to_string(http.status)
                + "): " + message;
            return false;
        }
    }

    if (!quotaError.empty()) {
        result->error = "Gemini quota is used up or not available for this API key. "
            "Wait for the quota to reset, check the plan and billing in Google AI Studio, "
            "or put another model name in gemini_model.txt next to DDSConv.exe.\n\n"
            "Last error: " + quotaError;
        return false;
    }
    result->error = "No Gemini image model could be used. "
        + (lastError.empty() ? std::string("Check your API key and quota.")
                             : ("Last error: " + lastError));
    return false;
}
