// The conversation in French (frFR): tutoiement and the short style of French game chat ("tranquille", "ça roule", "invite-moi").
// {cls}, {doing} and {prof} come in French (the words below); {zone}, {quest} and {guild} are the server's names. Keywords are
// written as ConvNormalize leaves a line: lower case, no apostrophes ("t'es" -> "tes", "d'où" -> "doù").

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsFr(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "tranquille", "ça va", "bof", "pas mal" },
        { "ça va bien, et toi ?", "ça roule", "pas mal, {doing}", "tranquille, {doing}", "je me plains pas" },
        { "très bien, merci de demander ! et toi ?", "ça va, {doing}. et de ton côté ?", "super, merci :)" } };
    static Pools const from = {
        { "du coin", "{zone}", "sais pas, {zone} là" },
        { "{zone} là", "du coin, {zone} en ce moment", "un peu de partout, {zone} pour l'instant" },
        { "juste un {cls} du coin, je suis à {zone} en ce moment", "un peu de partout, {zone} là, et toi ?", "je voyage beaucoup, là je suis à {zone} :)" } };
    static Pools const where = {
        { "{zone}", "{zone} là", "à {zone}" },
        { "je suis à {zone}", "{zone} là", "là-bas à {zone}", "en ce moment à {zone}" },
        { "je suis là-bas à {zone} :)", "en ce moment à {zone}, viens me voir !", "tu me trouveras à {zone}" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "niveau {lvl}" },
        { "{cls} niveau {lvl}", "je suis {lvl}, {cls}", "{lvl} {cls}, et toi ?", "niv {lvl}" },
        { "je suis niveau {lvl}, {cls} :)", "{cls} niveau {lvl}, et toi ?", "{lvl} {cls}, je monte encore" } };
    static Pools const cls = {
        { "{cls}", "{cls}, pourquoi ?", "{cls} quoi" },
        { "je suis {cls}", "{cls}, niveau {lvl}", "{cls} {lvl}", "je joue {cls}" },
        { "je suis {cls} :) niveau {lvl}", "{cls}, c'est trop fun !", "{cls}, et j'adore ça" } };
    static Pools const doing = {
        { "{doing}", "pas grand-chose", "{doing}, pourquoi" },
        { "{doing}", "pas grand-chose, {doing}", "{doing} à {zone}", "{doing}, et toi ?" },
        { "{doing} à {zone}, et toi ?", "{doing}, je m'amuse bien :)", "{doing}, et toi tu fais quoi ?" } };
    static Pools const group_free = {
        { "ok inv", "ok", "inv" },
        { "ok, invite-moi", "carrément ! invite-moi", "ça marche, invite-moi", "ouais pourquoi pas, inv" },
        { "avec plaisir, envoie-moi une invitation :)", "ça a l'air sympa, invite-moi et j'arrive", "volontiers, envoie juste l'invitation" } };
    static Pools const group_busy = {
        { "en groupe", "occupé", "peux pas" },
        { "déjà en groupe, désolé", "je suis avec un groupe là", "en groupe pour l'instant" },
        { "déjà en groupe, désolé ! plus tard peut-être :)", "je suis avec un groupe là, redemande-moi bientôt ?" } };
    static Pools const group_too_high = {
        { "trop bas pour toi", "t'es bien plus haut", "non, écart de niveau" },
        { "t'es un peu trop haut niveau pour moi, désolé", "je ferais que te ralentir, t'es bien plus haut", "désolé, nos niveaux sont trop éloignés" },
        { "désolé, t'es pas mal plus haut niveau, je te ralentirais :)", "t'es loin devant moi, je ferais que te freiner, désolé !" } };
    static Pools const group_not_now = {
        { "pas maintenant", "peux pas là", "plus tard" },
        { "pas maintenant, désolé", "peux pas là, je suis en plein truc", "peut-être tout à l'heure, pas maintenant" },
        { "pas maintenant désolé, un peu plus tard peut-être ? :)", "je peux pas là tout de suite, redemande dans quelques minutes ?" } };
    static Pools const quest_have = {
        { "{quest}", "sur {quest}", "je fais {quest}" },
        { "je suis sur {quest} aussi", "je fais {quest} là, t'as besoin de quoi ?", "{quest}, et toi ?" },
        { "je suis sur {quest} moi aussi, je t'aide si tu me dis où t'es :)", "je fais {quest} en ce moment, dis-moi où tu bloques" } };
    static Pools const quest_none = {
        { "quelle quête", "laquelle", "le nom ?" },
        { "quelle quête ?", "c'est quoi la quête ?", "elle s'appelle comment ta quête ?" },
        { "bien sûr, c'est quelle quête ?", "avec plaisir, elle s'appelle comment ?", "tu bloques où ? dis-moi où t'es :)" } };
    static Pools const trade_have = {
        { "{prof}", "je fais {prof}", "{prof}, pourquoi" },
        { "je fais {prof}", "{prof} ici, t'as besoin de quoi ?", "je suis {prof}, tu cherches quoi ?" },
        { "je fais {prof}, t'as besoin de quoi ?", "{prof}, je t'aide si je peux :)", "{prof}, dis-moi ce que tu cherches !" } };
    static Pools const trade_none = {
        { "non", "rien", "nan" },
        { "pas encore de métier", "pas vraiment, je monte encore", "rien pour l'instant" },
        { "pas encore de métier, désolé ! je monte encore :)", "j'en ai pas encore pris, plus tard peut-être !" } };
    static Pools const guild_have = {
        { "{guild}", "dans {guild}", "<{guild}>" },
        { "je suis dans {guild}", "{guild}, et toi ?", "je suis dans <{guild}>" },
        { "je suis dans <{guild}>, une bonne équipe :)", "<{guild}> pour moi, tu en cherches une ?" } };
    static Pools const guild_none = {
        { "non", "nan", "aucune" },
        { "pas de guilde", "dans aucune en ce moment", "sans guilde là" },
        { "pas de guilde en ce moment, vous recrutez ? :)", "pas encore de guilde, t'en connais une bien ?" } };
    static Pools const name = {
        { "{self}", "{self}", "c'est {self}" },
        { "je suis {self}", "{self}, et toi ?", "je m'appelle {self}" },
        { "je suis {self}, enchanté :)", "{self}, et toi c'est ?", "appelle-moi {self}" } };
    static Pools const insult = {
        { "si tu veux", "ok", "k" },
        { "ok d'accord", "pas sympa", "bon", "ouah ok" },
        { "c'est pas très gentil", "pas besoin de ça", "d'accord... je laisse passer :)" } };
    static Pools const compliment = {
        { "ok", "merci", "ouais" },
        { "merci !", "mci", "merci, toi aussi", "ça fait plaisir" },
        { "oh merci :)", "merci, c'est gentil !", "merci, t'es pas mal non plus :)" } };
    static Pools const bye = {
        { "salut", "à plus", "ciao" },
        { "à plus", "bye !", "à la prochaine", "à tout à l'heure" },
        { "salut, prends soin de toi :)", "à la prochaine !", "bonne soirée, à plus !" } };
    static Pools const greet_known = {
        { "yo", "salut", "wesh {sender}" },
        { "salut {sender}", "coucou {sender} !", "salut, quoi de neuf ?", "bonjour {sender}" },
        { "salut {sender} ! content de te voir :)", "coucou {sender}, prêt quand tu veux", "bonjour {sender}, je peux t'aider ?" } };
    static Pools const dir_here = {
        { "c'est ici", "t'y es", "ici" },
        { "c'est là que je suis", "t'es déjà tout près, je suis ici aussi" },
        { "c'est là que je suis :)", "t'y es presque, je suis dans la même zone" } };
    static Pools const dir = {
        { "{route}", "{dest} : {route}" },
        { "{dest} ? {route}", "{route}", "pour {dest}, {route}" },
        { "pour {dest}, {route}", "{dest} ? {route} :)", "{dest} : {route}. appuie sur M pour la carte si tu te perds" } };
    static Pools const duel_yes = {
        { "ok", "ok, envoie", "viens" },
        { "ok, envoie", "ok, c'est parti", "d'accord, envoie le duel", "ouais, pourquoi pas" },
        { "ok, envoie :)", "avec plaisir, envoie le duel", "ok, bonne chance !" } };
    static Pools const duel_not_now = {
        { "non", "pas maintenant", "occupé" },
        { "pas maintenant", "peut-être plus tard", "peux pas là, désolé" },
        { "désolé, pas maintenant, peut-être plus tard :)", "je peux pas en ce moment, redemande-moi tout à l'heure ?" } };
    static Pools const duel_too_far = {
        { "non, pas juste", "mdr non", "pas équitable" },
        { "nos niveaux sont trop éloignés", "pas un combat équitable, désolé", "ha, non, trop d'écart de niveau" },
        { "désolé, nos niveaux sont trop éloignés pour un duel équitable", "ce serait pas équitable, quand on sera plus proches en niveau :)" } };
    static Pools const duel_not_here = {
        { "pas ici", "peux pas ici" },
        { "on peut pas se battre en duel ici", "pas ici, désolé" },
        { "désolé, on peut pas faire de duel ici :)" } };
    static Pools const want_trade = {
        { "quoi", "pour quoi", "t'as quoi" },
        { "tu cherches quoi ?", "ça dépend, t'as besoin de quoi ?", "ok, t'as besoin de quoi ?", "tu penses à quoi ?" },
        { "bien sûr, tu cherches quoi ?", "avec plaisir, t'as besoin de quoi ?", "tu pensais à quoi ? :)" } };
    static Pools const thanks = {
        { "np", "ouais", "k" },
        { "np", "pas de souci", "quand tu veux", "de rien" },
        { "aucun problème :)", "quand tu veux !", "de rien, amuse-toi bien" } };
    static Pools const not_a_bot = {
        { "mdr non", "non ?", "j'ai l'air d'en être un", "c'est toi le bot" },
        { "mdr non, je joue juste", "non, pourquoi ?", "haha non", "non, je tape juste lentement" },
        { "haha non, juste un joueur normal :)", "non ! je profite du jeu, c'est tout", "non, juste moi derrière mon clavier :)" } };
    static Pools const like_it = {
        { "ça va", "ouais", "bien sûr" },
        { "ouais, c'est fun", "j'adore", "c'est sympa, je m'amuse", "ouais, j'y joue beaucoup" },
        { "oui, je m'éclate :)", "j'adore, ça me rappelle le bon vieux temps", "c'est super fun, et toi ?" } };
    static Pools const help = {
        { "pour quoi", "quoi", "quoi encore" },
        { "pour quoi ?", "ok, t'as besoin de quoi ?", "qu'est-ce qu'il y a ?", "peut-être, c'est quoi ?" },
        { "bien sûr, t'as besoin de quoi ? :)", "je t'aide si je peux, qu'est-ce qu'il y a ?", "je peux faire quoi pour toi ?" } };

    switch (intent)
    {
        case ConvIntent::Duel:
            return variant == int(DuelAnswer::Yes) ? duel_yes : variant == int(DuelAnswer::TooFar) ? duel_too_far
                 : variant == int(DuelAnswer::NotHere) ? duel_not_here : duel_not_now;
        case ConvIntent::WantTrade: return want_trade;
        case ConvIntent::Thanks: return thanks;
        case ConvIntent::AreYouBot: return not_a_bot;
        case ConvIntent::LikeIt: return like_it;
        case ConvIntent::Help: return help;
        case ConvIntent::HowAreYou: return how;
        case ConvIntent::WhereFrom: return from;
        case ConvIntent::WhereAreYou: return where;
        case ConvIntent::Level: return level;
        case ConvIntent::ClassSpec: return cls;
        case ConvIntent::WhatDoing: return doing;
        case ConvIntent::GroupInvite:
            return variant == int(GroupAnswer::InGroup) ? group_busy : variant == int(GroupAnswer::TooHigh) ? group_too_high
                 : variant == int(GroupAnswer::NotNow) ? group_not_now : group_free;
        case ConvIntent::QuestHelp: return variant ? quest_none : quest_have;
        case ConvIntent::Trade: return variant ? trade_none : trade_have;
        case ConvIntent::Guild: return variant ? guild_none : guild_have;
        case ConvIntent::Name: return name;
        case ConvIntent::Insult: return insult;
        case ConvIntent::Compliment: return compliment;
        case ConvIntent::Goodbye: return bye;
        case ConvIntent::Greeting: return greet_known;
        case ConvIntent::Directions: return variant ? dir_here : dir;
        default: break;
    }
    static Pools const empty;
    return empty;
}

} // namespace

LangData const& French()
{
    static LangData const d = {
        &PoolsFr,
        { { "quoi ?", "hein", "pardon ?" },
          { "tu veux dire quoi ?", "hm, je vois pas ce que tu veux dire", "tu peux répéter ?", "hein ? c'est-à-dire" },
          { "désolé, tu veux dire quoi ?", "je suis pas sûr de suivre, tu peux le dire autrement ?", "hm ? raconte-m'en un peu plus" } },
        { { "encore ?", "j'ai entendu", "oui oui" },
          { "tu l'as déjà dit", "j'ai entendu la première fois", "toujours là, autre chose ?", "ouais, je t'écoute" },
          { "tu l'as déjà dit :) qu'est-ce qui se passe ?", "je suis toujours là ! je peux t'aider ?", "compris du premier coup, merci :)" } },
        { { "...", "tu veux quoi", "arrête de spammer" },
          { "oui oui, je suis là", "tu répètes ça, t'as besoin de quoi ?", "je bouge pas, vas-y demande" },
          { "je suis juste là, dis-moi ce qu'il te faut :)", "on peut discuter, tu veux parler de quoi ?" } },
        { "pourquoi le murloc traverse la route ? mrglglgl",
          "combien de paladins pour changer une ampoule ? aucun, ils bullent et rentrent à la pierre de foyer",
          "un guerrier entre dans une taverne. il provoque tout le monde. on le jette dehors",
          "j'ai demandé à boire à un mage. maintenant j'ai une montagne d'eau",
          "un voleur sans camouflage, c'est quoi ? un guerrier",
          "ma pierre de foyer et moi, on a un point commun : toujours en recharge",
          "c'est pas faux, comme dirait l'autre",
          "les soigneurs ne meurent jamais d'ennui, seulement de celui qui pull le pack suivant",
          "pourquoi les gnomes adorent les raids ? ils peuvent enfin voir le boss d'en bas" },
        { "et toi ?", "et de ton côté ?", "et toi alors ?", "et toi, ça va ?" },
        { { "warrior", "guerrier" }, { "paladin", "paladin" }, { "hunter", "chasseur" }, { "rogue", "voleur" }, { "priest", "prêtre" },
          { "death knight", "chevalier de la mort" }, { "shaman", "chaman" }, { "mage", "mage" }, { "warlock", "démoniste" }, { "monk", "moine" },
          { "druid", "druide" }, { "demon hunter", "chasseur de démons" }, { "evoker", "évocateur" }, { "adventurer", "aventurier" },
          { "out questing", "je fais des quêtes" }, { "running errands in town", "je fais des courses en ville" },
          { "just wandering around", "je me balade" }, { "running with a group", "je suis avec un groupe" }, { "just hanging around", "je traîne" },
          { "alchemy", "alchimie" }, { "blacksmithing", "forge" }, { "enchanting", "enchantement" }, { "engineering", "ingénierie" },
          { "herbalism", "herboristerie" }, { "leatherworking", "travail du cuir" }, { "mining", "minage" }, { "skinning", "dépeçage" },
          { "tailoring", "couture" } },
        "et",
        "dans le coin",
        {
            { "Stormwind", { "hurlevent" }, "Hurlevent", "suis la route depuis la forêt d'Elwynn, ou prends le tram des profondeurs depuis Forgefer" },
            { "Ironforge", { "forgefer" }, "Forgefer", "c'est à Dun Morogh, ou prends le tram des profondeurs depuis Hurlevent" },
            { "Darnassus", { "darnassus" }, "Darnassus", "c'est en haut de Teldrassil, un bateau d'Auberdine à Sombrivage t'emmène à Rut'theran" },
            { "Orgrimmar", { "orgrimmar", "orgri" }, "Orgrimmar", "c'est à Durotar, le zeppelin depuis Tirisfal t'y amène direct" },
            { "Thunder Bluff", { "pitons-du-tonnerre", "les pitons" }, "Les Pitons-du-Tonnerre", "c'est sur les plateaux de Mulgore, prends l'ascenseur" },
            { "Undercity", { "fossoyeuse" }, "Fossoyeuse", "l'entrée est dans les clairières de Tirisfal, près des ruines de Lordaeron" },
            { "Elwynn Forest", { "forêt delwynn", "elwynn" }, "Forêt d'Elwynn", "c'est la forêt autour de Hurlevent, sors par la grande porte" },
            { "Westfall", { "marche de louest", "marche" }, "Marche de l'Ouest", "c'est juste à l'ouest de la forêt d'Elwynn" },
            { "Duskwood", { "bois de la pénombre", "pénombre" }, "Bois de la Pénombre", "c'est au sud de la forêt d'Elwynn" },
            { "Redridge Mountains", { "les carmines", "carmines" }, "Les Carmines", "c'est à l'est de la forêt d'Elwynn" },
            { "Dun Morogh", { "dun morogh" }, "Dun Morogh", "c'est la zone enneigée autour de Forgefer" },
            { "Loch Modan", { "loch modan" }, "Loch Modan", "c'est à l'est de Dun Morogh" },
            { "Teldrassil", { "teldrassil" }, "Teldrassil", "prends le bateau d'Auberdine à Sombrivage jusqu'à Rut'theran" },
            { "Darkshore", { "sombrivage" }, "Sombrivage", "c'est la côte au sud de Teldrassil, un bateau part de Rut'theran" },
            { "Durotar", { "durotar" }, "Durotar", "c'est la zone de départ des orcs, Orgrimmar y est, juste à l'est des Tarides" },
            { "Mulgore", { "mulgore" }, "Mulgore", "c'est au sud-ouest des Tarides, les Pitons-du-Tonnerre y sont" },
            { "The Barrens", { "tarides", "les tarides", "la croisée" }, "Les Tarides", "c'est entre Durotar et Mulgore, la ville principale c'est la Croisée" },
            { "Tirisfal Glades", { "tirisfal" }, "Clairières de Tirisfal", "c'est la zone de départ des morts-vivants, Fossoyeuse est en dessous" },
            { "the Deadmines", { "mortemines", "les mortemines" }, "Les Mortemines", "c'est sous Ruisselune dans la Marche de l'Ouest, l'entrée est dans la mine" },
            { "Wailing Caverns", { "cavernes des lamentations", "lamentations" }, "Cavernes des lamentations", "c'est dans les Tarides, une grotte près de l'oasis au sud-ouest de la Croisée" },
            { "Ragefire Chasm", { "gouffre de ragefeu", "ragefeu" }, "Gouffre de Ragefeu", "c'est dans Orgrimmar, dans la Faille de l'ombre" },
            { "Shadowfang Keep", { "donjon dombrecroc", "ombrecroc" }, "Donjon d'Ombrecroc", "c'est le château de la forêt des Pins-Argentés, près de Bois-du-Bûcher" },
            { "Blackfathom Deeps", { "profondeurs de brassenoire", "brassenoire" }, "Profondeurs de Brassenoire", "c'est sur la côte de Zoram, dans Orneval" },
            { "Gnomeregan", { "gnomeregan" }, "Gnomeregan", "c'est à Dun Morogh, à l'ouest de Forgefer" },
            { "Razorfen Kraul", { "kraal de tranchebauge", "tranchebauge" }, "Kraal de Tranchebauge", "c'est tout au sud des Tarides, près des Mille pointes" },
            { "the Scarlet Monastery", { "monastère écarlate", "monastère" }, "Monastère écarlate", "c'est au nord-est des clairières de Tirisfal" },
            { "the Stockade", { "la prison" }, "La Prison", "c'est dans Hurlevent" },
        },
        {
            /* you */        { "tu", "toi", "tes" },   // not "ton" / "ta" / "te": English words too
            /* insult */     { "débile", "crétin", "boulet", "naze", "nul", "ta gueule", "tg", "abruti" },
            /* bot */        { "ia", "robot", "humain", "vrai joueur", "programme", "script" },
            /* bye */        { "au revoir", "à plus", "a plus", "bonne nuit", "je dois y aller", "à la prochaine", "bisous", "je file" },
            /* thanks */     { "merci", "mci", "merci beaucoup", "merci bien" },
            /* joke */       { "blague", "une blague", "fais-moi rire", "raconte une blague" },
            /* duel */       { "en duel", "un duel" },
            /* way */        { "comment aller", "comment on va", "comment je vais", "où est", "où se trouve", "ou est", "chemin pour", "le chemin" },
            /* quest */      { "quête", "quêtes", "quete", "quetes" },
            /* quest_plea */ { "aide", "aider", "où", "comment", "bloqué", "trouver" },
            /* quest_join */ { "ensemble", "avec moi", "on fait" },
            /* guild */      { "guilde", "guildes" },
            /* trade */      { "métier", "métiers", "metier", "crafter", "recette", "minage", "herboristerie", "dépeçage", "couture",
                               "alchimie", "ingénierie", "travail du cuir", "enchantement", "pêche" },
            /* want_trade */ { "échange", "échanger", "commerce" },
            /* where_from */ { "tu viens doù", "doù tu viens", "tu viens dou" },
            /* name */       { "comment tu tappelles", "tu tappelles comment", "ton nom", "qui es-tu" },
            /* where_you */  { "tes où", "tu es où", "où es-tu", "tes ou", "tu es ou" },
            /* level */      { "niveau", "niv" },
            /* cls */        { "quelle classe", "tu joues quoi", "ta classe", "ta spé" },
            /* how */        { "ça va", "ca va", "comment ça va", "comment vas-tu", "la forme", "quoi de neuf" },
            /* doing */      { "tu fais quoi", "questce que tu fais", "tu fais koi", "occupé" },
            /* group */      { "groupe", "grp", "donjon", "raid", "invite", "inv" },
            /* group_ask */  { "tu veux", "on fait", "rejoindre", "viens", "partant", "dispo", "besoin" },
            /* like */       { "tu aimes", "ça te plaît", "ca te plait", "tu kiffes" },
            /* help */       { "aide-moi", "aide moi", "tu peux maider", "besoin daide", "à laide", "au secours" },
            /* compliment */ { "génial", "trop fort", "bravo", "le meilleur", "tes fort", "super" },
            /* greet */      { "salut", "bonjour", "bonsoir", "coucou", "wesh", "slt" },
            /* question */   { "pourquoi", "comment", "où", "qui", "quand", "quoi", "tu", "est-ce" },
        },
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
