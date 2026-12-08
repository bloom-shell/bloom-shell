#pragma once
// What a QR code found on the screen holds, read the way the snip overlay offers it: a link to open, an e-mail address, a phone number,
// a Wi-Fi network (its password to copy), or plain text. As the QML shell's QrCodeHint.qml.

#include <cctype>
#include <string>

namespace qrcontent {

struct Content {
    std::string icon;      // a Material Symbols name
    std::string label;     // what it is ("Link", "Wi-Fi network"...), English: the caller translates it
    std::string display;   // what the card shows
    std::string url;       // what "Open" opens ("": nothing to open)
    std::string copy;      // what "Copy" puts in the clipboard
    std::string copyText;  // the copy button's text when it is the main action ("Copy", "Copy password")
};

inline std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
inline bool startsWith(const std::string& s, const char* prefix) { return lower(s.substr(0, std::char_traits<char>::length(prefix))) == prefix; }
inline bool oneWord(const std::string& s) {
    for (char c : s) if (std::isspace(static_cast<unsigned char>(c))) return false;
    return !s.empty();
}
inline std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}
// %XX escapes of a mailto: address.
inline std::string percentDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) && std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else out += s[i];
    }
    return out;
}
// A field of a WIFI: code (`WIFI:T:WPA;S:name;P:secret;;`), with its backslash escapes undone.
inline std::string wifiField(const std::string& text, char key) {
    size_t i = 5;  // (after "WIFI:")
    while (i < text.size()) {
        const bool match = std::toupper(static_cast<unsigned char>(text[i])) == key && i + 1 < text.size() && text[i + 1] == ':';
        size_t j = i + (match ? 2 : 0);
        std::string value;
        while (j < text.size() && text[j] != ';') {
            if (text[j] == '\\' && j + 1 < text.size()) j++;
            value += text[j++];
        }
        if (match) return value;
        i = j + 1;
    }
    return "";
}
inline std::string oneLine(const std::string& s) {
    std::string out;
    bool space = false;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) { space = true; continue; }
        if (space && !out.empty()) out += ' ';
        space = false;
        out += c;
    }
    return out;
}

inline Content read(const std::string& raw) {
    const std::string text = trim(raw);
    if ((startsWith(text, "http://") || startsWith(text, "https://")) && oneWord(text)) return {"link", "Link", text, text, text, ""};
    if (startsWith(text, "www.") && oneWord(text)) return {"link", "Link", text, "https://" + text, text, ""};
    if (startsWith(text, "mailto:")) {
        const std::string address = percentDecode(text.substr(7, text.find('?') == std::string::npos ? std::string::npos : text.find('?') - 7));
        return {"mail", "Email", address, text, address, ""};
    }
    if (startsWith(text, "tel:")) return {"call", "Phone number", text.substr(4), text, text.substr(4), ""};
    if (startsWith(text, "wifi:")) {
        const std::string ssid = wifiField(text, 'S'), password = wifiField(text, 'P');
        return {"wifi", "Wi-Fi network", ssid.empty() ? text : ssid, "", password.empty() ? ssid : password, password.empty() ? "Copy" : "Copy password"};
    }
    return {"notes", "Text", oneLine(text), "", text, "Copy"};
}

}  // namespace qrcontent
