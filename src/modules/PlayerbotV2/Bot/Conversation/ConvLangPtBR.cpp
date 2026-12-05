// The conversation in Brazilian Portuguese (ptBR): você to the player, vocês to a group, the style of Brazilian game chat
// ("de boa", "bora", "valeu", "kkkk"); not European Portuguese. {cls}, {doing} and {prof} come in Portuguese (the words below);
// {zone}, {quest} and {guild} are the server's names. Keywords are written as ConvNormalize leaves a line: lower case, no
// apostrophes, no punctuation.

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsPt(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "de boa", "suave", "mais ou menos", "na luta" },
        { "tudo certo, e você?", "tô bem", "de boa, {doing}", "suave, {doing}", "não posso reclamar" },
        { "tudo ótimo, valeu por perguntar! e você?", "tô bem, {doing}. e aí, como você tá?", "muito bem, valeu :)" } };
    static Pools const from = {
        { "daqui mesmo", "{zone}", "sei lá, {zone} agora" },
        { "{zone} agora", "daqui, agora em {zone}", "já rodei tudo, agora {zone}" },
        { "só um {cls} daqui, tô em {zone} agora", "de todo lugar, agora {zone}, e você?", "viajo muito, agora tô em {zone} :)" } };
    static Pools const where = {
        { "{zone}", "{zone} agora", "em {zone}" },
        { "tô em {zone}", "{zone} agora", "lá em {zone}", "agora em {zone}" },
        { "tô lá em {zone} :)", "agora em {zone}, vem me achar!", "você me acha em {zone}" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "nível {lvl}" },
        { "{cls} nível {lvl}", "sou {lvl}, {cls}", "{lvl} {cls}, e você?", "nv {lvl}" },
        { "sou nível {lvl}, {cls} :)", "{cls} nível {lvl}, e você?", "{lvl} {cls}, ainda upando" } };
    static Pools const cls = {
        { "{cls}", "{cls}, por quê?", "{cls}, ué" },
        { "sou {cls}", "{cls}, nível {lvl}", "{cls} {lvl}", "jogo de {cls}" },
        { "sou {cls} :) nível {lvl}", "{cls}, é muito divertido!", "{cls}, e eu amo" } };
    static Pools const doing = {
        { "{doing}", "nada demais", "{doing}, por quê?" },
        { "{doing}", "nada demais, {doing}", "{doing} em {zone}", "{doing}, e você?" },
        { "{doing} em {zone}, e você?", "{doing}, curtindo :)", "{doing}, e você, tá fazendo o quê?" } };
    static Pools const group_free = {
        { "ok inv", "beleza", "inv" },
        { "beleza, me convida", "claro! me convida", "fechou, me convida", "bora, por que não? inv" },
        { "claro, me manda um convite :)", "parece divertido, me convida que eu vou", "com prazer, manda o convite" } };
    static Pools const group_busy = {
        { "em grupo", "ocupado", "não dá" },
        { "já tô num grupo, foi mal", "tô com um grupo agora", "em grupo agora" },
        { "já tô num grupo, foi mal! quem sabe depois :)", "tô com um grupo agora, me chama daqui a pouco?" } };
    static Pools const group_too_high = {
        { "muito baixo pra você", "você é bem mais alto", "não, diferença de nível" },
        { "você é meio alto de nível pra mim, foi mal", "eu só ia te atrasar, você é bem mais alto", "foi mal, nossos níveis tão muito longe" },
        { "foi mal, você tá bem mais alto, eu só ia te segurar :)", "você tá muito na frente, eu só ia atrasar, foi mal!" } };
    static Pools const group_not_now = {
        { "agora não", "não dá agora", "depois" },
        { "agora não, foi mal", "não dá agora, tô no meio de uma coisa", "quem sabe daqui a pouco, agora não" },
        { "agora não, foi mal, um pouco mais tarde? :)", "agora não consigo, me chama daqui uns minutos?" } };
    static Pools const quest_have = {
        { "{quest}", "na {quest}", "fazendo {quest}" },
        { "também tô na {quest}", "fazendo {quest} agora, precisa de quê?", "{quest}, e você?" },
        { "também tô na {quest}, te ajudo se você me falar onde tá :)", "tô fazendo {quest} agora, fala onde você travou" } };
    static Pools const quest_none = {
        { "qual missão", "qual", "nome?" },
        { "qual missão?", "que missão é?", "como chama a missão?" },
        { "claro, qual missão é?", "com prazer, como ela chama?", "onde você travou? me fala onde você tá :)" } };
    static Pools const trade_have = {
        { "{prof}", "faço {prof}", "{prof}, por quê?" },
        { "tenho {prof}", "{prof} aqui, precisa de quê?", "faço {prof}, tá procurando o quê?" },
        { "tenho {prof}, precisa de quê?", "{prof}, te ajudo se der :)", "{prof}, fala o que você procura!" } };
    static Pools const trade_none = {
        { "não", "nada", "nops" },
        { "ainda sem profissão", "não muito, ainda upando", "nada ainda" },
        { "ainda sem profissão, foi mal! upando :)", "ainda não peguei nenhuma, quem sabe depois!" } };
    static Pools const guild_have = {
        { "{guild}", "na {guild}", "<{guild}>" },
        { "tô na {guild}", "{guild}, e você?", "tô na <{guild}>" },
        { "tô na <{guild}>, galera gente boa :)", "<{guild}>, tá procurando uma?" } };
    static Pools const guild_none = {
        { "não", "nops", "nenhuma" },
        { "sem guilda", "em nenhuma agora", "sem guilda no momento" },
        { "sem guilda agora, vocês tão recrutando? :)", "ainda sem guilda, conhece alguma boa?" } };
    static Pools const name = {
        { "{self}", "{self}", "é {self}" },
        { "sou {self}", "{self}, e você?", "meu nome é {self}" },
        { "sou {self}, prazer :)", "{self}, e você é?", "pode me chamar de {self}" } };
    static Pools const insult = {
        { "tá bom", "ok", "k" },
        { "tá bom então", "que feio", "beleza", "nossa ok" },
        { "isso não foi muito legal", "não precisava disso", "beleza... deixo passar :)" } };
    static Pools const compliment = {
        { "ok", "valeu", "é" },
        { "valeu!", "vlw", "valeu, você também", "agradeço" },
        { "ah, valeu :)", "obrigado, que gentil!", "valeu, você também é brabo :)" } };
    static Pools const bye = {
        { "tchau", "falou", "fui" },
        { "falou", "tchau!", "a gente se vê", "até mais" },
        { "tchau, se cuida :)", "a gente se vê!", "boa noite, falou!" } };
    static Pools const greet_known = {
        { "eae", "opa", "fala {sender}" },
        { "oi {sender}", "salve {sender}!", "e aí, beleza?", "olá {sender}" },
        { "oi {sender}! bom te ver :)", "e aí {sender}, pronto quando quiser", "olá {sender}, como posso ajudar?" } };
    static Pools const dir_here = {
        { "é aqui", "você já tá aqui", "aqui" },
        { "é aqui que eu tô", "você já tá perto, eu tô aqui também" },
        { "é aqui que eu tô :)", "você quase chegou, tô na mesma zona" } };
    static Pools const dir = {
        { "{route}", "{dest}: {route}" },
        { "{dest}? {route}", "{route}", "pra {dest}, {route}" },
        { "pra {dest}, {route}", "{dest}? {route} :)", "{dest}: {route}. aperta M pro mapa se você se perder" } };
    static Pools const duel_yes = {
        { "bora", "ok, manda", "vem" },
        { "ok, manda", "beleza, bora", "pode mandar o duelo", "claro, por que não?" },
        { "ok, manda aí :)", "com prazer, manda o duelo", "ok, boa sorte!" } };
    static Pools const duel_not_now = {
        { "não", "agora não", "ocupado" },
        { "agora não", "quem sabe depois", "não dá agora, foi mal" },
        { "foi mal, agora não, quem sabe depois :)", "agora não consigo, me chama daqui a pouco?" } };
    static Pools const duel_too_far = {
        { "não, injusto", "kkk não", "não ia ser justo" },
        { "nossos níveis tão muito longe", "não ia ser uma luta justa, foi mal", "rá, não, diferença de nível demais" },
        { "foi mal, nossos níveis tão longe demais pra um duelo justo", "não ia ser justo, quando a gente tiver mais perto de nível :)" } };
    static Pools const duel_not_here = {
        { "aqui não", "não dá aqui" },
        { "aqui não dá pra duelar", "aqui dentro não, foi mal" },
        { "foi mal, aqui dentro a gente não pode duelar :)" } };
    static Pools const want_trade = {
        { "o quê", "pelo quê", "tem o quê" },
        { "tá procurando o quê?", "depende, precisa de quê?", "beleza, precisa de quê?", "tá pensando em quê?" },
        { "claro, tá procurando o quê?", "com prazer, precisa de quê?", "no que você tava pensando? :)" } };
    static Pools const thanks = {
        { "np", "é", "k" },
        { "np", "de boa", "quando quiser", "de nada" },
        { "sem problema nenhum :)", "quando quiser!", "de nada, divirta-se" } };
    static Pools const not_a_bot = {
        { "kkk não", "não?", "pareço um?", "bot é você" },
        { "kkk não, só tô jogando", "não, por quê?", "haha não", "não, só digito devagar" },
        { "haha não, só um jogador normal :)", "não! só curtindo o jogo", "não, só eu no meu teclado :)" } };
    static Pools const like_it = {
        { "é legal", "sim", "claro" },
        { "sim, é divertido", "amo", "é legal, tô curtindo", "sim, jogo pra caramba" },
        { "sim, tô curtindo demais :)", "amo, lembra os velhos tempos", "é muito divertido, e você?" } };
    static Pools const help = {
        { "com o quê", "o quê", "que foi" },
        { "com o quê?", "claro, precisa de quê?", "que foi?", "talvez, o que é?" },
        { "claro, precisa de quê? :)", "te ajudo se eu puder, que foi?", "o que posso fazer por você?" } };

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

LangData const& Brazilian()
{
    static LangData const d = {
        &PoolsPt,
        { { "quê?", "hã?", "como?" },
          { "como assim?", "hm, não entendi o que você quis dizer", "pode repetir?", "hã? do que você tá falando?" },
          { "foi mal, como assim?", "não sei se entendi, fala de outro jeito?", "hm? me conta mais" } },
        { { "de novo?", "ouvi", "sim, sim" },
          { "você já falou isso", "ouvi da primeira vez", "ainda tô aqui, mais alguma coisa?", "aham, tô ouvindo" },
          { "você já falou isso :) o que foi?", "ainda tô aqui! posso ajudar?", "entendi de primeira, valeu :)" } },
        { { "...", "o que você quer", "para de spammar" },
          { "tá, tá, tô aqui", "você fica repetindo, precisa de quê?", "não vou sair daqui, pode perguntar" },
          { "tô bem aqui, fala o que você precisa :)", "bora conversar, quer falar sobre o quê?" } },
        { "por que o múrloc atravessou a estrada? mrglglgl",
          "quantos paladinos pra trocar uma lâmpada? nenhum, eles dão bolha e usam a pedra de regresso",
          "um guerreiro entra numa taverna. provoca todo mundo. é expulso",
          "pedi uma bebida pro mago. agora tenho uma montanha de água",
          "o que é um ladino sem furtividade? um guerreiro",
          "eu e minha pedra de regresso temos muito em comum, a gente vive em recarga",
          "curador não morre de tédio, só de quem puxa o próximo pack",
          "por que gnomo ama raide? porque finalmente vê o chefe de baixo",
          "o tank puxou tudo de novo, deu ruim kkkk" },
        { "e você?", "e aí, e você?", "e contigo?", "e você, como tá?" },
        { { "warrior", "guerreiro" }, { "paladin", "paladino" }, { "hunter", "caçador" }, { "rogue", "ladino" }, { "priest", "sacerdote" },
          { "death knight", "cavaleiro da morte" }, { "shaman", "xamã" }, { "mage", "mago" }, { "warlock", "bruxo" }, { "monk", "monge" },
          { "druid", "druida" }, { "demon hunter", "caçador de demônios" }, { "evoker", "conjurante" }, { "adventurer", "aventureiro" },
          { "out questing", "fazendo missão" }, { "running errands in town", "resolvendo umas coisas na cidade" },
          { "just wandering around", "dando um rolê" }, { "running with a group", "com um grupo" }, { "just hanging around", "só de boa" },
          { "alchemy", "alquimia" }, { "blacksmithing", "ferraria" }, { "enchanting", "encantamento" }, { "engineering", "engenharia" },
          { "herbalism", "herborismo" }, { "leatherworking", "couraria" }, { "mining", "mineração" }, { "skinning", "esfolamento" },
          { "tailoring", "alfaiataria" } },
        "e",
        "por aqui",
        {
            { "Stormwind", { "ventobravo" }, "Ventobravo", "segue a estrada saindo da Floresta de Elwynn, ou pega o Metrô Correfundo em Altaforja" },
            { "Ironforge", { "altaforja" }, "Altaforja", "fica em Dun Morogh, ou pega o Metrô Correfundo em Ventobravo" },
            { "Darnassus", { "darnassus" }, "Darnassus", "fica lá em cima em Teldrassil, um barco de Auberdine na Costa Negra te leva pra Rut'theran" },
            { "Orgrimmar", { "orgrimmar", "org" }, "Orgrimmar", "fica em Durotar, o zepelim das Clareiras de Tirisfal te deixa lá" },
            { "Thunder Bluff", { "penhasco do trovão", "penhasco" }, "Penhasco do Trovão", "fica nos planaltos de Mulgore, sobe pelo elevador" },
            { "Undercity", { "cidade baixa" }, "Cidade Baixa", "a entrada fica nas Clareiras de Tirisfal, perto das ruínas de Lordaeron" },
            { "Elwynn Forest", { "floresta de elwynn", "elwynn" }, "Floresta de Elwynn", "é a floresta em volta de Ventobravo, sai pelo portão principal" },
            { "Westfall", { "cerro oeste" }, "Cerro Oeste", "fica logo a oeste da Floresta de Elwynn" },
            { "Duskwood", { "floresta do crepúsculo", "crepúsculo" }, "Floresta do Crepúsculo", "fica ao sul da Floresta de Elwynn" },
            { "Redridge Mountains", { "montanhas cristarrubra", "cristarrubra" }, "Montanhas Cristarrubra", "fica a leste da Floresta de Elwynn" },
            { "Dun Morogh", { "dun morogh" }, "Dun Morogh", "é a zona nevada em volta de Altaforja" },
            { "Loch Modan", { "loch modan" }, "Loch Modan", "fica a leste de Dun Morogh" },
            { "Teldrassil", { "teldrassil" }, "Teldrassil", "pega o barco de Auberdine na Costa Negra até Rut'theran" },
            { "Darkshore", { "costa negra" }, "Costa Negra", "é a costa ao sul de Teldrassil, tem barco saindo de Rut'theran" },
            { "Durotar", { "durotar" }, "Durotar", "é a zona inicial dos orcs, Orgrimmar fica lá, logo a leste dos Sertões" },
            { "Mulgore", { "mulgore" }, "Mulgore", "fica a sudoeste dos Sertões, o Penhasco do Trovão fica lá" },
            { "The Barrens", { "sertões", "os sertões", "encruzilhada" }, "Sertões", "fica entre Durotar e Mulgore, a vila principal é a Encruzilhada" },
            { "Tirisfal Glades", { "clareiras de tirisfal", "tirisfal" }, "Clareiras de Tirisfal", "é a zona inicial dos mortos-vivos, a Cidade Baixa fica embaixo" },
            { "the Deadmines", { "minas mortas" }, "Minas Mortas", "ficam debaixo de Vila Lua Negra no Cerro Oeste, a entrada é na mina" },
            { "Wailing Caverns", { "caverna ululante", "ululante" }, "Caverna Ululante", "fica nos Sertões, numa caverna perto do oásis a sudoeste da Encruzilhada" },
            { "Ragefire Chasm", { "cavernas ígneas", "ígneas" }, "Cavernas Ígneas", "fica dentro de Orgrimmar, na Fenda das Sombras" },
            { "Shadowfang Keep", { "bastilha da presa negra", "presa negra" }, "Bastilha da Presa Negra", "é o castelo na Floresta de Pinhaprata" },
            { "Blackfathom Deeps", { "profundezas negras" }, "Profundezas Negras", "fica no litoral de Vale Gris" },
            { "Gnomeregan", { "gnomeregan" }, "Gnomeregan", "fica em Dun Morogh, a oeste de Altaforja" },
            { "Razorfen Kraul", { "urzal dos tuscos", "urzal" }, "Urzal dos Tuscos", "fica bem no sul dos Sertões, perto de Mil Agulhas" },
            { "the Scarlet Monastery", { "monastério escarlate", "monastério" }, "Monastério Escarlate", "fica no nordeste das Clareiras de Tirisfal" },
            { "the Stockade", { "o cárcere", "cárcere" }, "O Cárcere", "fica dentro de Ventobravo" },
        },
        {
            /* you */        { "você", "vc", "voce", "tu" },
            /* insult */     { "noob", "burro", "idiota", "lixo", "ruim demais", "cala a boca", "otário", "inútil" },
            /* bot */        { "ia", "robô", "humano", "pessoa de verdade", "jogador de verdade", "programa", "script" },
            /* bye */        { "tchau", "falou", "até mais", "fui", "boa noite", "vou nessa", "até amanhã", "flw" },
            /* thanks */     { "valeu", "vlw", "obrigado", "obrigada", "brigado", "muito obrigado" },
            /* joke */       { "piada", "uma piada", "me faz rir", "conta uma piada" },
            /* duel */       { "duelo", "duelar", "x1" },
            /* way */        { "como chego", "como eu chego", "como vou", "onde fica", "onde é", "caminho pra", "como chega" },
            /* quest */      { "missão", "missões", "missao", "quest" },
            /* quest_plea */ { "ajuda", "ajudar", "me ajuda", "onde", "como", "travei", "travado", "achar" },
            /* quest_join */ { "junto", "comigo", "bora fazer", "quer fazer" },
            /* guild */      { "guilda", "guildas" },
            /* trade */      { "profissão", "profissões", "craftar", "fabricar", "receita", "mineração", "herborismo", "esfolamento",
                               "alfaiataria", "alquimia", "ferraria", "engenharia", "couraria", "encantamento", "pesca", "culinária" },
            /* want_trade */ { "trocar", "troca", "negociar" },
            /* where_from */ { "de onde você é", "de onde vc é", "você é de onde" },
            /* name */       { "qual seu nome", "como você se chama", "seu nome", "quem é você" },
            /* where_you */  { "onde você tá", "cadê você", "onde vc ta", "onde você está" },
            /* level */      { "nível", "nivel", "nv", "lvl" },
            /* cls */        { "qual classe", "que classe", "joga de quê", "sua classe", "sua spec" },
            /* how */        { "tudo bem", "tudo bom", "como você tá", "como vai", "beleza", "suave", "de boa" },
            /* doing */      { "fazendo o quê", "tá fazendo o quê", "o que você tá fazendo", "ocupado" },
            /* group */      { "grupo", "masmorra", "raide", "convida", "inv", "dungeon" },
            /* group_ask */  { "quer", "bora", "topa", "vem", "precisa", "entrar" },
            /* like */       { "você gosta", "curte", "tá curtindo" },
            /* help */       { "me ajuda", "pode me ajudar", "preciso de ajuda", "socorro" },
            /* compliment */ { "brabo", "monstro", "o melhor", "mito", "mandou bem" },
            /* greet */      { "oi", "olá", "ola", "salve", "eae", "e aí", "bom dia", "boa tarde", "opa" },
            /* question */   { "por que", "porque", "como", "onde", "quem", "quando", "que", "você", "vc", "tem" },
        },
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
