#include "merle_core.h"
#include "../network/jsonr.h"
#include "../network/netdata.h"
#include <stdio.h>
#include <string.h>

namespace merle {

constexpr size_t MAX_ANSWER = 8000, MAX_FRAME = 16384, MAX_TURN_BYTES = 1200;

static std::string str(jr::V v, size_t max) {
  std::string out(max, 0);
  jr::str(v, &out[0], max);
  out.resize(strlen(out.c_str()));
  return out;
}

void apply(Turn& t, const std::string& event, const std::string& data) {
  jr::V d = jr::parse(data.data(), data.size());
  if (!d) return;
  if (event == "text") {
    std::string s = str(jr::get(d, "t"), data.size() + 1);
    if (t.answer.size() + s.size() <= MAX_ANSWER) t.answer += s;
    t.state = Turn::Writing;
  } else if (event == "discard") {
    t.answer.clear();
    t.state = Turn::Waiting;
  } else if (event == "status") {
    t.tool = str(jr::get(d, "tool"), 24);
    t.state = Turn::Waiting;
  } else if (event == "sources") {
    t.sources.clear();
    jr::V it;
    for (jr::V items = jr::get(d, "items"); t.sources.size() < 6 && jr::next(items, it);) {
      Source s = {str(jr::get(it, "href"), 160), str(jr::get(it, "label"), 64)};
      if (!s.href.empty()) t.sources.push_back(s);
    }
  } else if (event == "actions") {
    t.actions.clear();
    jr::V it;
    for (jr::V items = jr::get(d, "items"); t.actions.size() < 3 && jr::next(items, it);) {
      Action a = {str(jr::get(it, "do"), 16), str(jr::get(it, "ref"), 16)};
      if (!a.what.empty()) t.actions.push_back(a);
    }
  } else if (event == "handoff") {
    t.handoff = true;
  } else if (event == "done") {
    t.state = Turn::Done;
    t.cut = jr::get(d, "cut") && *jr::get(d, "cut").p == 't';
  } else if (event == "error") {
    t.code = str(jr::get(d, "code"), 24);
    t.state = Turn::Error;
  }
}

void Sse::feed(const char* data, size_t n, Turn& turn) {
  for (size_t i = 0; i < n; i++)
    if (data[i] != '\r') buf += data[i];
  size_t end;
  while ((end = buf.find("\n\n")) != std::string::npos) {
    std::string event, payload;
    for (size_t at = 0; at < end;) {
      size_t eol = buf.find('\n', at);
      if (eol > end) eol = end;
      if (!buf.compare(at, 7, "event: ")) event = buf.substr(at + 7, eol - at - 7);
      else if (!buf.compare(at, 6, "data: ")) payload = buf.substr(at + 6, eol - at - 6);
      at = eol + 1;
    }
    buf.erase(0, end + 2);
    if (!event.empty() && turn.running()) apply(turn, event, payload);
  }
  if (buf.size() > MAX_FRAME) buf.clear();   // not a stream of events: never grow without end
}

static void quote(std::string& out, const std::string& s) {
  out += '"';
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c < 0x20) { char u[8]; snprintf(u, sizeof u, "\\u%04x", c); out += u; }
    else out += c;
  }
  out += '"';
}

static std::string cut(std::string s, size_t max) {
  s.push_back(0);
  netdata::cut_utf8(&s[0], max);
  s.resize(strlen(s.c_str()));
  return s;
}

std::string request_body(const std::string& question, const std::vector<Turn>& history, const std::string& relay,
                         const std::string& area) {
  std::string out = "{\"question\":";
  quote(out, cut(question, MAX_QUESTION));
  out += ",\"lang\":\"fr\"";
  std::vector<const Turn*> done;
  for (const Turn& t : history)
    if (t.state == Turn::Done) done.push_back(&t);
  for (size_t i = done.size() > 3 ? done.size() - 3 : 0, first = i; i < done.size(); i++) {
    out += i == first ? ",\"history\":[" : ",";
    out += "{\"role\":\"user\",\"text\":";
    quote(out, cut(done[i]->question, MAX_TURN_BYTES));
    out += "},{\"role\":\"assistant\",\"text\":";
    quote(out, cut(done[i]->answer, MAX_TURN_BYTES));
    out += "}";
    if (i + 1 == done.size()) out += "]";
  }
  if (!relay.empty() || !area.empty()) {
    out += ",\"context\":{\"view\":\"ask\"";
    if (!relay.empty()) { out += ",\"relay\":"; quote(out, relay); }
    if (!area.empty()) { out += ",\"area\":"; quote(out, area); }
    out += "}";
  }
  return out + "}";
}

std::string readable(const std::string& md, NameFn name) {
  std::string out;
  size_t n = md.size();
  for (size_t i = 0; i < n;) {
    char c = md[i];
    bool line_start = i == 0 || md[i - 1] == '\n';
    if (line_start && c == '#') { while (i < n && (md[i] == '#' || md[i] == ' ')) i++; continue; }
    if (line_start && c == '-' && (i + 1 == n || md[i + 1] == ' ')) { out += "•"; i++; continue; }
    if (c == '`') { i++; continue; }
    if (c == '*') {
      if (i + 1 == n) break;   // maybe the first half of "**"
      if (md[i + 1] == '*') { i += 2; continue; }
    }
    if (c == '[') {
      if (i + 1 == n) break;
      if (md[i + 1] == '[') {
        size_t end = md.find("]]", i + 2);
        if (end == std::string::npos) {
          if (n - i <= 13) break;   // the reference is still arriving
        } else if (end - i - 2 == 8) {
          std::string ref = md.substr(i + 2, 8);
          uint32_t id = netdata::key_id(ref.c_str());
          const char* found = id && name ? name(id) : nullptr;
          if (found) out += found;
          else out += "le répéteur " + ref;
          i = end + 2;
          continue;
        }
      }
    }
    out += c;
    i++;
  }
  return out;
}

std::string source_url(const std::string& base, const std::string& href) {
  if (href.find_first_of(" \n\t\"<>\\") != std::string::npos) return "";
  auto starts = [&](const char* p) { return href.rfind(p, 0) == 0; };
  if (starts("#") || starts("privacy") || starts("api.")) return base + "/" + href;
  if (starts("https://github.com/0xmagicduck/bemeshlink.app/")) return href;
  return "";
}

std::string source_label(const Source& s) {
  static const char* const T[][2] = {
    {"overview", "Accueil du réseau"}, {"incidents", "Pannes"}, {"regions", "Provinces"}, {"map", "Carte"},
    {"repeaters", "Répéteurs"}, {"join", "Rejoindre le réseau"}, {"heard", "Suis-je entendu ?"}, {"help", "Aide et méthode"},
    {"wardrive", "Wardriving"}, {"packets", "Paquets"}, {"traffic", "Trafic"}, {"observers", "Observateurs"},
    {"radio", "Radio"}, {"planner", "Où aider"}, {"reach", "Portée d’un lieu"}, {"fragile", "Points faibles"},
    {"stuck", "Goulets"}, {"between", "Entre provinces"}, {"replay", "Revoir cette heure"}, {"quality", "Qualité"},
  };
  for (auto& t : T)
    if (s.label == t[0]) return t[1];
  std::string l = s.label.empty() ? "Source" : s.label;
  l.push_back(0);
  netdata::clean_name(&l[0]);
  l.resize(strlen(l.c_str()));
  return l;
}

const char* error_fr(const std::string& c, int status) {
  if (c == "busy") return "Merle répond déjà à d’autres questions. Réessayez dans un instant.";
  if (c == "rate") return "Trop de questions d’un coup. Attendez une minute.";
  if (c == "daily") return "Vous avez atteint le nombre de questions du jour. Revenez demain.";
  if (c == "budget") return "Merle a épuisé son budget pour le moment. Le reste du site fonctionne normalement.";
  if (c == "paused") return "Merle est coupé pour le moment. Le reste du site fonctionne normalement.";
  if (c == "refusal") return "Merle ne répondra pas à cette question. Posez-en une sur le réseau.";
  if (c == "too_long") return "Cette question est trop longue.";
  if (c == "invalid" || c == "origin") return "Le serveur n’a pas compris la question. Mettez le firmware à jour.";
  if (c == "timeout") return "La réponse a pris trop de temps. Réessayez.";
  if (status == 405) return "L’assistant n’est pas activé sur ce serveur.";
  if (status == 429) return "Limite de questions atteinte. Réessayez plus tard.";
  if (c == "network" || status <= 0) return "La connexion a été perdue. Vérifiez le Wi-Fi puis réessayez.";
  return "Merle n’est pas disponible pour le moment.";
}
bool can_retry(const std::string& c) { return c != "daily" && c != "budget" && c != "paused" && c != "refusal" && c != "too_long"; }

const char* tool_fr(const std::string& t) {
  static const char* const T[][2] = {
    {"area_state", "Lecture des scores"}, {"incidents", "Lecture des pannes"}, {"find_relays", "Recherche des répéteurs"},
    {"relay", "Lecture de la fiche d’un répéteur"}, {"weak_points", "Recherche des points faibles"},
    {"traffic", "Lecture du trafic"}, {"hour", "Retour à cette heure-là"}, {"between_areas", "Liens entre provinces"},
    {"reach", "Calcul de la couverture"}, {"compare", "Comparaison avec avant"}, {"search_docs", "Recherche dans l’aide"},
    {"offer_human", "Préparation d’un message"}, {"wait", "Question déjà en cours, on attend sa réponse"},
  };
  for (auto& x : T)
    if (t == x[0]) return x[1];
  return "Merle réfléchit";
}
}  // namespace merle
