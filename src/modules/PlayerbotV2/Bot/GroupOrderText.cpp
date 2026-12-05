#include "GroupOrderText.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace Playerbot::V2 {

namespace {

// Everyday words for the commonest orders, exact lines only ("follow me please" stays chatter). Karrz typed "wait here" in party
// chat (2026-11-08): a bot answered "wait, got it" (BotChatReactor's acknowledgement) and nobody waited; "follow me", "come here",
// "mount up" and "get off your mount" likewise only got a reply. The Russian lines are the ones the Russian testers use; the
// other languages say the same orders the way players of that client type them (both Spanish forms: vosotros and ustedes).
struct Alias { std::string_view words; std::string_view order; };
constexpr Alias kAliases[] = {
    // English
    { "wait", "stay" }, { "wait here", "stay" }, { "stay here", "stay" }, { "wait for me", "stay" }, { "hold position", "stay" },
    { "follow me", "follow" }, { "come with me", "follow" }, { "with me", "follow" }, { "come here", "come" },
    { "mount up", "mount" }, { "get mounted", "mount" }, { "get off your mount", "dismount" },
    { "stop dance", "stop dance" }, { "stop dancing", "stop dancing" },
    { "stop emote", "stop emote" }, { "stop emoting", "stop emoting" },
    // Russian
    { "по коням", "mount" }, { "жди", "stay" }, { "стой", "stay" }, { "за мной", "follow" },
    { "ждите", "stay" }, { "стойте", "stay" }, { "ко мне", "come" }, { "спешиться", "dismount" },
    // German
    { "folgt mir", "follow" }, { "folg mir", "follow" }, { "mir nach", "follow" }, { "alle mir nach", "follow" },
    { "kommt mit", "follow" }, { "komm mit", "follow" },
    { "wartet", "stay" }, { "wartet hier", "stay" }, { "warte hier", "stay" }, { "bleibt hier", "stay" }, { "bleib hier", "stay" },
    { "stehen bleiben", "stay" }, { "position halten", "stay" },
    { "kommt her", "come" }, { "komm her", "come" }, { "zu mir", "come" },
    { "aufsitzen", "mount" }, { "aufmounten", "mount" }, { "absitzen", "dismount" }, { "abmounten", "dismount" },
    // French
    { "suivez-moi", "follow" }, { "suivez moi", "follow" }, { "suis-moi", "follow" }, { "suis moi", "follow" }, { "avec moi", "follow" },
    { "attendez", "stay" }, { "attendez ici", "stay" }, { "attends ici", "stay" }, { "restez ici", "stay" }, { "reste ici", "stay" },
    { "bougez pas", "stay" }, { "venez ici", "come" }, { "viens ici", "come" }, { "venez", "come" },
    { "en selle", "mount" }, { "montez", "mount" }, { "pied à terre", "dismount" }, { "descendez", "dismount" },
    // Spanish (Spain and Latin America)
    { "seguidme", "follow" }, { "síganme", "follow" }, { "siganme", "follow" }, { "sígueme", "follow" }, { "sigueme", "follow" },
    { "conmigo", "follow" },
    { "esperad", "stay" }, { "esperen", "stay" }, { "esperad aquí", "stay" }, { "esperad aqui", "stay" }, { "esperen aquí", "stay" },
    { "esperen aqui", "stay" }, { "espera aquí", "stay" }, { "espera aqui", "stay" }, { "quedaos aquí", "stay" },
    { "quédense aquí", "stay" }, { "quedense aqui", "stay" },
    { "venid aquí", "come" }, { "venid aqui", "come" }, { "vengan aquí", "come" }, { "vengan aqui", "come" }, { "ven aquí", "come" },
    { "ven aqui", "come" }, { "venid", "come" }, { "vengan", "come" },
    { "a montar", "mount" }, { "montad", "mount" }, { "monten", "mount" }, { "desmontad", "dismount" }, { "desmonten", "dismount" },
    // Brazilian Portuguese
    { "me sigam", "follow" }, { "sigam-me", "follow" }, { "sigam me", "follow" }, { "me segue", "follow" }, { "comigo", "follow" },
    { "esperem", "stay" }, { "esperem aqui", "stay" }, { "fiquem aqui", "stay" }, { "fica aqui", "stay" }, { "espera aí", "stay" },
    { "venham aqui", "come" }, { "vem aqui", "come" }, { "venham", "come" }, { "cola aqui", "come" },
    { "montem", "mount" }, { "desmontem", "dismount" },
    // Korean
    { "따라와", "follow" }, { "따라와요", "follow" }, { "따라오세요", "follow" }, { "나 따라와", "follow" },
    { "기다려", "stay" }, { "기다려요", "stay" }, { "여기서 기다려", "stay" }, { "대기", "stay" }, { "멈춰", "stay" },
    { "이리 와", "come" }, { "이리와", "come" }, { "여기로 와", "come" }, { "이리 와요", "come" },
    { "탈것 타", "mount" }, { "탈것 내려", "dismount" },
    // Simplified Chinese
    { "跟我来", "follow" }, { "跟着我", "follow" }, { "跟上", "follow" }, { "跟我走", "follow" },
    { "在这等", "stay" }, { "原地等待", "stay" }, { "别动", "stay" }, { "待命", "stay" },
    { "过来", "come" }, { "来这里", "come" }, { "到我这来", "come" },
    { "上坐骑", "mount" }, { "下坐骑", "dismount" },
    // Traditional Chinese
    { "跟我來", "follow" }, { "跟著我", "follow" },
    { "在這等", "stay" }, { "別動", "stay" }, { "原地待命", "stay" },
    { "過來", "come" }, { "來這裡", "come" }, { "到我這來", "come" },
    { "上坐騎", "mount" }, { "下坐騎", "dismount" },
};

// Cuts the end marks a line may carry: ASCII ! . and blanks, and the full-width ！ 。 of Chinese and Korean input; a leading ¡.
std::string_view TrimMarks(std::string_view s)
{
    for (bool cut = true; cut && !s.empty();)
    {
        cut = false;
        char const c = s.back();
        if (c == '!' || c == '.' || c == ' ' || c == '	')
        {
            s.remove_suffix(1);
            cut = true;
        }
        else if (s.size() >= 3 && (s.substr(s.size() - 3) == "！" || s.substr(s.size() - 3) == "。"))
        {
            s.remove_suffix(3);
            cut = true;
        }
    }
    while (!s.empty() && s.front() == ' ')
        s.remove_prefix(1);
    if (s.substr(0, 2) == "¡")
        s.remove_prefix(2);
    return s;
}

} // namespace

std::optional<std::string> EverydayOrder(std::string_view msg)
{
    std::string lower(msg);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(c < 0x80 ? std::tolower(c) : c); });
    std::string_view const said = TrimMarks(lower);
    if (said.empty())
        return std::nullopt;
    for (Alias const& a : kAliases)
        if (said == a.words)
            return std::string(a.order);
    return std::nullopt;
}

std::optional<std::string> ClassifyGroupOrder(std::string_view msg, bool owner_words)
{
    if (msg.empty() || msg.front() == ';')
        return std::nullopt;
    std::string order(msg);
    std::transform(order.begin(), order.end(), order.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    order.erase(0, order.find_first_not_of(" \t"));
    order.erase(order.find_last_not_of(" \t") + 1);
    if (order.empty())
        return std::nullopt;
    // "assist" is "attack my target"; "pull" sends the tanks at it and the rest follow once it is engaged; "flee"
    // breaks off and runs back to the sender; "release" makes every dead bot release its spirit and run back to its
    // corpse (living ones ignore it).
    // "fallback" (also "fall back", "back") runs every bot to the rally point and re-forms there; "rally here"
    // sets that point (BotCommandParser OrderFallback). "pull back" (also "pullback", "pull and back") is the main
    // tank's pull-and-return: ranged opener, run to the rally point, tank the mob there (OrderPullBack). "mount" and
    // "dismount" are the parser's own words (MountIntent / DismountIntent): with AI chat on they went to the language model as
    // chatter and the bots only talked back (Karrz, 2026-11-08). Exact phrases only.
    // The owner's plain-language words (Playerbot.Behavior.OwnerCommands, BotCommandParser OwnerWordOrder) are exact
    // phrases too: summon, passive / defensive / aggressive, the questions who / help / stats / gear / inventory, the
    // quest orders, loot / loot all, sell grey, repair. "drop quest <name>" is an argument order below.
    // "lead" / "lead on" / "lead pause" / "lead off" hand the lead of a 5-man dungeon to the tank bot and back (BotCommandParser
    // ApplyLeadOrder, the ForeverBots Lead button).
    static constexpr std::array<std::string_view, 24> kGroupOrders =
        { "follow", "stay", "hold", "resume", "attack", "come", "disengage", "assist", "pull", "flee", "release",
          "fallback", "fall back", "pull back", "pullback", "pull and back", "back", "rally here", "mount", "dismount",
          "lead", "lead on", "lead pause", "lead off" };
    // "stance nofight" / "stance defensive" / "stance aggressive" (and the older add-on's "stance passive") are the ForeverBots panel's
    // own re-send of its stance (BotCommandParser): stance only.
    static constexpr std::array<std::string_view, 24> kOwnerWords =
        { "summon", "passive", "defensive", "aggressive", "stance passive", "stance aggressive", "stance defensive", "stance nofight", "who", "help", "stats", "gear", "inventory",
          "quests", "quest list", "accept", "accept all", "turn in", "turnin", "share", "loot", "loot all",
          "sell grey", "repair" };
    // The other spellings of "sell grey" the whisper takes (BotCommandParser): as a bare party line only "sell grey" was an order, so
    // a party "s *" (the ike3 word) or "sell junk" went to the chatter and no bot sold (GitHub #41, 2026-12-01).
    // "sell", "sell all", "sell *" and "sell everything" too: the same reporter tried them in party and nothing answered (12-02).
    if (owner_words && (order == "sell gray" || order == "sell junk" || order == "sell trash" || order == "s *" || order == "sell your junk" ||
                        order == "sell" || order == "sell all" || order == "sell *" || order == "sell everything"))
        order = "sell grey";
    bool const owner_word = owner_words &&
        (std::find(kOwnerWords.begin(), kOwnerWords.end(), order) != kOwnerWords.end() || order.rfind("drop quest ", 0) == 0);
    // Formation / spacing / main tank orders carry an argument ("formation circle", "spacing tight", "set main tank X").
    // Gear orders: "equip <item link / name / upgrades / best>", "use your best gear" (BotCommandParser OrderEquip).
    // "use <object>" (an altar, brazier, lever, orb; BotCommandParser "use") is unambiguous as a bare party line, so it needs no ";"
    // (Karrz typed "use altar" / "use orb" in party chat and nothing answered, 2026-10-23). A bare "use" alone still says nothing.
    bool const arg_order = order.rfind("gear ", 0) == 0 || order == "equip" || order.rfind("equip ", 0) == 0 || order == "use your best gear" ||
        order.rfind("use ", 0) == 0 ||
        order == "wear your best gear" || order.rfind("formation ", 0) == 0 || order.rfind("spacing ", 0) == 0 ||
        order == "spread out" || order == "spaced out" || order == "tight" || order == "close" ||
        order == "maintank" || order == "main tank" || order == "set main tank" ||
        order.rfind("set main tank ", 0) == 0 || order.rfind("main tank ", 0) == 0 || order.rfind("maintank ", 0) == 0 ||
        // The ForeverBots panel's icon assignment, follow distance and tank-marker orders (each bot stores its own part
        // and only the lowest-guid bot answers, see BotCommandParser OrderAssign / OrderDistance / OrderTankMarker).
        order.rfind("assign ", 0) == 0 || order.rfind("distance ", 0) == 0 || order.rfind("follow distance ", 0) == 0 ||
        order.rfind("tank ", 0) == 0 || order == "clear tanks" || order == "clear tank" ||
        order.rfind("rti ", 0) == 0 || order.rfind("pull rti", 0) == 0 ||
        // The panel's CC switch: "crowdcontrol on|off" (also "cc on|off"), answered once for the whole group.
        order.rfind("crowdcontrol ", 0) == 0 || order.rfind("crowd control ", 0) == 0 || order == "cc on" || order == "cc off" ||
        // The panel's Ignore target button and key: the owner's own list, answered once (BotCommandParser::ApplyIgnoreOrder).
        order == "ignore target" || order == "ignore clear" ||
        // The Positions tab's words: "place <shape> [gap] [here|target] [who...]", answered once (BotCommandParser::ApplyPlaceOrder).
        order.rfind("place ", 0) == 0 ||
        // The panel's Raid reset button (BotCommandParser::ApplyRaidResetOrder), answered once.
        order == "raid reset" || order == "reset raid";
    if (!arg_order && !owner_word)
        if (std::optional<std::string> everyday = EverydayOrder(order))
            return everyday;
    if (!arg_order && !owner_word && std::find(kGroupOrders.begin(), kGroupOrders.end(), order) == kGroupOrders.end())
        return std::nullopt;
    if (order == "assist")
        order = "attack";
    // "pull rti" is a Pull on the marked mob: one tank pulls the skull (else cross) when nothing is selected. Read as its own words it
    // reached every bot, and every tank-role bot pulled the owner's selection.
    if (order.rfind("pull rti", 0) == 0)
        order = "pull";
    if (order == "pullback" || order == "pull and back")
        order = "pull back";
    return order;
}

std::optional<std::string> AddressedGroupOrder(std::string_view msg, std::function<bool(std::string_view)> const& is_group_bot)
{
    if (msg.empty() || msg.front() == ';')
        return std::nullopt;
    auto const begin = msg.find_first_not_of(" \t");
    if (begin == std::string_view::npos)
        return std::nullopt;
    msg.remove_prefix(begin);
    auto const sep = msg.find_first_of(" \t");
    if (sep == std::string_view::npos)
        return std::nullopt;
    std::string_view name = msg.substr(0, sep);
    while (!name.empty() && (name.back() == ',' || name.back() == ':'))
        name.remove_suffix(1);
    std::string_view rest = msg.substr(sep + 1);
    auto const rest_begin = rest.find_first_not_of(" \t");
    if (name.empty() || rest_begin == std::string_view::npos)
        return std::nullopt;
    rest.remove_prefix(rest_begin);
    rest = rest.substr(0, rest.find_last_not_of(" \t") + 1);
    std::string lower(name);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    if (lower == "all" || lower == "everyone" || lower == "everybody")
        return "squad:" + std::string(rest);
    if (!is_group_bot(name))
        return std::nullopt;
    return std::string(name) + ":" + std::string(rest);
}

std::optional<std::string> ClassifyAddonOrder(std::string_view prefix, std::string_view text, bool owner_words)
{
    if (prefix != kAddonOrderPrefix)
        return std::nullopt;
    return ClassifyGroupOrder(text, owner_words);
}

}  // namespace Playerbot::V2
