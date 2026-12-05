// The conversation in Latin American Spanish (esMX): tú to the player and ustedes to a group, Mexican chat ("qué onda", "chido",
// "órale", "va"), never "coger" (rude there). {cls}, {doing} and {prof} come in Spanish; {zone}, {quest} and {guild} are the server's names.
// Keywords are written as ConvNormalize leaves a line: lower case, no apostrophes, no punctuation (¿ and ¡ are dropped too).

#include "ConvLang.h"

namespace Playerbot::V2::ConvData {

namespace {

Pools const& PoolsMx(ConvIntent intent, int variant)
{
    static Pools const how = {
        { "bien", "chido", "ahí la llevo", "aquí andamos" },
        { "bien, ¿y tú?", "todo bien", "no me quejo, {doing}", "tranqui, {doing}", "bien chido" },
        { "muy bien, ¡gracias por preguntar! ¿y tú?", "bien, {doing}. ¿y tú qué tal?", "genial, gracias :)" } };
    static Pools const from = {
        { "de por aquí", "{zone}", "ni idea, {zone} ahora" },
        { "{zone} ahora", "de por aquí, ahora en {zone}", "he estado en todas partes, ahora {zone}" },
        { "un {cls} de por aquí, ahora estoy en {zone}", "de todas partes, ahora {zone}, ¿y tú?", "viajo mucho, ahora estoy en {zone} :)" } };
    static Pools const where = {
        { "{zone}", "{zone} ahora", "en {zone}" },
        { "estoy en {zone}", "{zone} ahora", "por {zone}", "ahora mismo en {zone}" },
        { "ando por {zone} :)", "ahora mismo en {zone}, ¡ven a buscarme!", "me encontrarás en {zone}" } };
    static Pools const level = {
        { "{lvl}", "{lvl} {cls}", "nivel {lvl}" },
        { "{cls} de nivel {lvl}", "soy {lvl}, {cls}", "{lvl} {cls}, ¿y tú?", "niv {lvl}" },
        { "soy nivel {lvl}, {cls} :)", "{cls} de nivel {lvl}, ¿y tú?", "{lvl} {cls}, todavía subiendo" } };
    static Pools const cls = {
        { "{cls}", "{cls}, ¿por?", "{cls}, ya ves" },
        { "soy {cls}", "{cls}, nivel {lvl}", "{cls} {lvl}", "juego de {cls}" },
        { "soy {cls} :) nivel {lvl}", "{cls}, ¡está bien chido!", "{cls}, y me encanta" } };
    static Pools const doing = {
        { "{doing}", "poca cosa", "{doing}, ¿por?" },
        { "{doing}", "poca cosa, {doing}", "{doing} en {zone}", "{doing}, ¿y tú?" },
        { "{doing} en {zone}, ¿y tú?", "{doing}, me lo estoy pasando bien :)", "{doing}, ¿y tú qué haces?" } };
    static Pools const group_free = {
        { "va inv", "va", "inv" },
        { "va, invítame", "¡claro! invítame", "suena bien, invítame", "sí, ¿por qué no?, inv" },
        { "claro, mándame una invitación :)", "suena divertido, invítame y voy", "encantado, manda la invitación" } };
    static Pools const group_busy = {
        { "en grupo", "ocupado", "no puedo" },
        { "ya estoy en un grupo, lo siento", "voy con un grupo ahora", "en grupo ahora mismo" },
        { "ya estoy en un grupo, ¡lo siento! quizás luego :)", "voy con un grupo ahora, ¿me lo pides en un rato?" } };
    static Pools const group_too_high = {
        { "muy bajo para ti", "eres mucho más alto", "no, diferencia de nivel" },
        { "eres un poco alto de nivel para mí, lo siento", "solo te frenaría, eres mucho más alto", "lo siento, nuestros niveles están muy lejos" },
        { "lo siento, eres bastante más alto, solo te retrasaría :)", "vas muy por delante, solo te frenaría, ¡lo siento!" } };
    static Pools const group_not_now = {
        { "ahora no", "no puedo ahora", "luego" },
        { "ahora no, lo siento", "no puedo ahora, estoy en medio de algo", "quizás en un rato, ahora no" },
        { "ahora no, lo siento, ¿un poco más tarde? :)", "ahora mismo no puedo, ¿me lo pides en unos minutos?" } };
    static Pools const quest_have = {
        { "{quest}", "con {quest}", "haciendo {quest}" },
        { "yo también estoy con {quest}", "haciendo {quest} ahora, ¿qué necesitas?", "{quest}, ¿y tú?" },
        { "yo también estoy con {quest}, te ayudo si me dices dónde estás :)", "estoy con {quest} ahora, dime dónde te atascas" } };
    static Pools const quest_none = {
        { "qué misión", "cuál", "¿nombre?" },
        { "¿qué misión?", "¿cuál es la misión?", "¿cómo se llama la misión?" },
        { "claro, ¿qué misión es?", "encantado, ¿cómo se llama?", "¿dónde te atascas? dime dónde estás :)" } };
    static Pools const trade_have = {
        { "{prof}", "hago {prof}", "{prof}, ¿por?" },
        { "tengo {prof}", "{prof} por aquí, ¿qué necesitas?", "hago {prof}, ¿qué buscas?" },
        { "tengo {prof}, ¿qué necesitas?", "{prof}, te ayudo si puedo :)", "{prof}, ¡dime qué buscas!" } };
    static Pools const trade_none = {
        { "no", "nada", "nop" },
        { "todavía sin profesiones", "no mucho, todavía subiendo", "nada aún" },
        { "todavía sin profesiones, ¡lo siento! subiendo nivel :)", "aún no he tomado ninguna, ¡quizás luego!" } };
    static Pools const guild_have = {
        { "{guild}", "en {guild}", "<{guild}>" },
        { "estoy en {guild}", "{guild}, ¿y tú?", "estoy en <{guild}>" },
        { "estoy en <{guild}>, buena gente :)", "<{guild}>, ¿buscas una?" } };
    static Pools const guild_none = {
        { "no", "nop", "ninguna" },
        { "sin hermandad", "en ninguna ahora", "sin hermandad de momento" },
        { "sin hermandad ahora, ¿están reclutando? :)", "todavía sin hermandad, ¿conoces alguna buena?" } };
    static Pools const name = {
        { "{self}", "{self}", "soy {self}" },
        { "soy {self}", "{self}, ¿y tú?", "me llamo {self}" },
        { "soy {self}, encantado :)", "{self}, ¿y tú quién eres?", "llámame {self}" } };
    static Pools const insult = {
        { "lo que tú digas", "va", "k" },
        { "bueno pues", "qué feo", "bueno", "órale pues" },
        { "eso no ha sido muy bonito", "no hacía falta", "va... lo dejo pasar :)" } };
    static Pools const compliment = {
        { "va", "gracias", "ya" },
        { "¡gracias!", "grax", "gracias, tú también", "se agradece" },
        { "ay, gracias :)", "gracias, ¡qué buena onda!", "gracias, tú tampoco estás nada mal :)" } };
    static Pools const bye = {
        { "bye", "nos vemos", "nos vidrios" },
        { "hasta luego", "¡adiós!", "nos vemos", "hasta otra" },
        { "adiós, ¡cuídate! :)", "¡nos vemos!", "que vaya bien, ¡chao!" } };
    static Pools const greet_known = {
        { "qué onda", "hola", "quiubo {sender}" },
        { "hola {sender}", "¡buenas {sender}!", "quiubo, ¿qué onda?", "hola {sender}" },
        { "¡hola {sender}! qué bien verte :)", "ey {sender}, listo cuando quieras", "hola {sender}, ¿en qué te ayudo?" } };
    static Pools const dir_here = {
        { "es aquí", "ya estás", "aquí" },
        { "ahí es donde estoy", "ya estás cerca, yo también estoy aquí" },
        { "ahí es donde estoy :)", "casi estás, estoy en la misma zona" } };
    static Pools const dir = {
        { "{route}", "{dest}: {route}" },
        { "¿{dest}? {route}", "{route}", "para {dest}, {route}" },
        { "para {dest}, {route}", "¿{dest}? {route} :)", "{dest}: {route}. pulsa M para el mapa si te pierdes" } };
    static Pools const duel_yes = {
        { "va", "va, mándalo", "ándale" },
        { "va, mándalo", "órale, va", "ándale, manda el duelo", "claro, ¿por qué no?" },
        { "órale, mándalo :)", "encantado, manda el duelo", "va, ¡suerte!" } };
    static Pools const duel_not_now = {
        { "no", "ahora no", "ocupado" },
        { "ahora no", "quizás luego", "no puedo ahora, lo siento" },
        { "lo siento, ahora no, quizás luego :)", "ahora mismo no puedo, ¿me lo pides en un rato?" } };
    static Pools const duel_too_far = {
        { "no, injusto", "jaja no", "no sería justo" },
        { "nuestros niveles están muy lejos", "no sería un combate justo, lo siento", "ja, no, demasiada diferencia de nivel" },
        { "lo siento, nuestros niveles están muy lejos para un duelo justo", "no sería justo, cuando estemos más cerca de nivel :)" } };
    static Pools const duel_not_here = {
        { "aquí no", "no se puede aquí" },
        { "aquí no se puede batir en duelo", "aquí dentro no, lo siento" },
        { "lo siento, aquí dentro no podemos hacer duelos :)" } };
    static Pools const want_trade = {
        { "qué", "por qué cosa", "qué tienes" },
        { "¿qué buscas?", "depende, ¿qué necesitas?", "va, ¿qué necesitas?", "¿qué tienes en mente?" },
        { "claro, ¿qué buscas?", "encantado, ¿qué necesitas?", "¿en qué estabas pensando? :)" } };
    static Pools const thanks = {
        { "np", "sí", "k" },
        { "np", "no hay de qué", "cuando quieras", "de nada" },
        { "ningún problema :)", "¡cuando quieras!", "de nada, pásalo bien" } };
    static Pools const not_a_bot = {
        { "jaja no", "¿no?", "¿parezco uno?", "bot tú" },
        { "jaja no, nomás estoy jugando", "no, ¿por?", "jaja no", "no, solo escribo lento" },
        { "jaja no, un jugador normal :)", "¡no! solo disfruto del juego", "no, solo yo con mi teclado :)" } };
    static Pools const like_it = {
        { "está bien", "sí", "claro" },
        { "sí, está chido", "me encanta", "está chido, me lo paso bien", "sí, juego un buen" },
        { "sí, me lo estoy pasando genial :)", "me encanta, me recuerda a los viejos tiempos", "es muy divertido, ¿y a ti?" } };
    static Pools const help = {
        { "con qué", "qué", "qué pasa" },
        { "¿con qué?", "claro, ¿qué necesitas?", "¿qué pasa?", "quizás, ¿qué es?" },
        { "claro, ¿qué necesitas? :)", "te ayudo si puedo, ¿qué pasa?", "¿qué puedo hacer por ti?" } };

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

LangData const& SpanishMexico()
{
    static LangData const d = {
        &PoolsMx,
        { { "¿qué?", "¿eh?", "¿cómo?" },
          { "¿qué quieres decir?", "mm, no entiendo lo que dices", "¿lo repites?", "¿eh? ¿a qué te refieres?" },
          { "perdona, ¿qué quieres decir?", "no sé si te sigo, ¿me lo dices de otra forma?", "¿mm? cuéntame un poco más" } },
        { { "¿otra vez?", "te he oído", "sí, sí" },
          { "eso ya lo has dicho", "te oí a la primera", "sigo aquí, ¿algo más?", "sí, te escucho" },
          { "eso ya lo has dicho :) ¿qué pasa?", "¡sigo aquí! ¿te ayudo en algo?", "entendido a la primera, gracias :)" } },
        { { "...", "qué quieres", "deja de spamear" },
          { "que sí, que estoy aquí", "lo repites mucho, ¿qué necesitas?", "no me voy a ningún lado, pregunta" },
          { "estoy aquí mismo, dime qué necesitas :)", "podemos charlar, ¿de qué quieres hablar?" } },
        { "¿por qué cruzó el múrloc la carretera? mrglglgl",
          "¿cuántos paladines hacen falta para cambiar una bombilla? ninguno, se meten en la burbuja y usan la piedra de hogar",
          "entra un guerrero en una taberna. provoca a todo el mundo. lo echan",
          "le pedí a un mago algo de beber. ahora tengo una montaña de agua",
          "¿qué es un pícaro sin sigilo? un guerrero",
          "mi piedra de hogar y yo tenemos mucho en común: siempre en tiempo de reutilización",
          "los sanadores no mueren de aburrimiento, solo del que pullea el siguiente grupo",
          "¿por qué a los gnomos les encantan las bandas? porque por fin ven al jefe desde abajo",
          "¿qué le dijo un pícaro a otro? nada, ninguno de los dos se vio" },
        { "¿y tú?", "¿y por tu parte?", "¿y tú qué tal?", "¿y tú cómo vas?" },
        { { "warrior", "guerrero" }, { "paladin", "paladín" }, { "hunter", "cazador" }, { "rogue", "pícaro" }, { "priest", "sacerdote" },
          { "death knight", "caballero de la muerte" }, { "shaman", "chamán" }, { "mage", "mago" }, { "warlock", "brujo" }, { "monk", "monje" },
          { "druid", "druida" }, { "demon hunter", "cazador de demonios" }, { "evoker", "evocador" }, { "adventurer", "aventurero" },
          { "out questing", "haciendo misiones" }, { "running errands in town", "haciendo recados en la ciudad" },
          { "just wandering around", "dando la vuelta" }, { "running with a group", "con un grupo" }, { "just hanging around", "nomás pasando el rato" },
          { "alchemy", "alquimia" }, { "blacksmithing", "herrería" }, { "enchanting", "encantamiento" }, { "engineering", "ingeniería" },
          { "herbalism", "herboristería" }, { "leatherworking", "peletería" }, { "mining", "minería" }, { "skinning", "desuello" },
          { "tailoring", "sastrería" } },
        "y",
        "por aquí",
        {
            { "Stormwind", { "ventormenta" }, "Ventormenta", "sigue el camino desde el bosque de Elwynn, o toma el Tranvía Subterráneo desde Forjaz" },
            { "Ironforge", { "forjaz" }, "Forjaz", "está en Dun Morogh, o toma el Tranvía Subterráneo desde Ventormenta" },
            { "Darnassus", { "darnassus" }, "Darnassus", "está arriba en Teldrassil, un barco desde Auberdine en Costa Oscura te lleva a Rut'theran" },
            { "Orgrimmar", { "orgrimmar", "orgri" }, "Orgrimmar", "está en Durotar, el zepelín desde Claros de Tirisfal te deja allí" },
            { "Thunder Bluff", { "cima del trueno", "cima" }, "Cima del Trueno", "está en las mesetas de Mulgore, sube en el ascensor" },
            { "Undercity", { "entrañas" }, "Entrañas", "la entrada está en Claros de Tirisfal, junto a las ruinas de Lordaeron" },
            { "Elwynn Forest", { "bosque de elwynn", "elwynn" }, "Bosque de Elwynn", "es el bosque alrededor de Ventormenta, sal por la puerta principal" },
            { "Westfall", { "páramos de poniente", "páramos" }, "Páramos de Poniente", "está justo al oeste del bosque de Elwynn" },
            { "Duskwood", { "bosque del ocaso", "ocaso" }, "Bosque del Ocaso", "está al sur del bosque de Elwynn" },
            { "Redridge Mountains", { "montañas crestagrana", "crestagrana" }, "Montañas Crestagrana", "está al este del bosque de Elwynn" },
            { "Dun Morogh", { "dun morogh" }, "Dun Morogh", "es la zona nevada alrededor de Forjaz" },
            { "Loch Modan", { "loch modan" }, "Loch Modan", "está al este de Dun Morogh" },
            { "Teldrassil", { "teldrassil" }, "Teldrassil", "toma el barco desde Auberdine en Costa Oscura hasta Rut'theran" },
            { "Darkshore", { "costa oscura" }, "Costa Oscura", "es la costa al sur de Teldrassil, hay barco desde Rut'theran" },
            { "Durotar", { "durotar" }, "Durotar", "es la zona inicial de los orcos, ahí está Orgrimmar, justo al este de Los Baldíos" },
            { "Mulgore", { "mulgore" }, "Mulgore", "está al suroeste de Los Baldíos, ahí está Cima del Trueno" },
            { "The Barrens", { "los baldíos", "baldíos", "el cruce" }, "Los Baldíos", "está entre Durotar y Mulgore, el pueblo principal es El Cruce" },
            { "Tirisfal Glades", { "claros de tirisfal", "tirisfal" }, "Claros de Tirisfal", "es la zona inicial de los no-muertos, Entrañas está debajo" },
            { "the Deadmines", { "minas de la muerte", "las minas" }, "Minas de la Muerte", "están bajo Arroyo de la Luna en los Páramos de Poniente, la entrada está en la mina" },
            { "Wailing Caverns", { "cuevas de los lamentos", "lamentos" }, "Cuevas de los Lamentos", "están en Los Baldíos, en una cueva junto al oasis al suroeste de El Cruce" },
            { "Ragefire Chasm", { "sima ígnea", "sima" }, "Sima Ígnea", "está dentro de Orgrimmar, en la Hendidura de las Sombras" },
            { "Shadowfang Keep", { "castillo de colmillo oscuro", "colmillo oscuro" }, "Castillo de Colmillo Oscuro", "es el castillo del Bosque de Argénteos, cerca del Aserradero" },
            { "Blackfathom Deeps", { "cavernas de brazanegra", "brazanegra" }, "Cavernas de Brazanegra", "están en la costa de Vallefresno" },
            { "Gnomeregan", { "gnomeregan" }, "Gnomeregan", "está en Dun Morogh, al oeste de Forjaz" },
            { "Razorfen Kraul", { "horado rajacieno", "rajacieno" }, "Horado Rajacieno", "está al sur de Los Baldíos, junto a Las Mil Agujas" },
            { "the Scarlet Monastery", { "monasterio escarlata", "monasterio" }, "Monasterio Escarlata", "está al noreste de Claros de Tirisfal" },
            { "the Stockade", { "las mazmorras", "mazmorras de ventormenta" }, "Las Mazmorras", "están dentro de Ventormenta" },
        },
        {
            /* you */        { "tú", "te", "ti", "contigo", "eres", "estás" },
            /* insult */     { "pendejo", "menso", "baboso", "manco", "paquete", "tonto", "idiota", "imbécil", "subnormal", "cállate", "inútil", "pringado" },
            /* bot */        { "ia", "robot", "humano", "persona real", "jugador real", "programa", "script" },
            /* bye */        { "nos vidrios", "ahí nos vemos", "bye", "adiós", "adios", "hasta luego", "nos vemos", "chao", "buenas noches", "me voy", "me voy a jetear", "hasta mañana" },
            /* thanks */     { "gracias", "grax", "muchas gracias", "mil gracias" },
            /* joke */       { "chiste", "un chiste", "cuéntame algo gracioso" },
            /* duel */       { "duelo", "duelos", "un duelo" },
            /* way */        { "cómo llego", "como llego", "cómo voy", "dónde está", "donde esta", "dónde queda", "el camino a", "cómo se va" },
            /* quest */      { "misión", "misiones", "mision", "misiones" },
            /* quest_plea */ { "ayuda", "ayudar", "ayúdame", "dónde", "cómo", "atascado", "encontrar" },
            /* quest_join */ { "juntos", "conmigo", "hacemos", "quieres" },
            /* guild */      { "hermandad", "hermandades" },
            /* trade */      { "profesión", "profesiones", "fabricar", "receta", "minería", "herboristería", "desuello", "sastrería",
                               "alquimia", "herrería", "ingeniería", "peletería", "encantamiento", "pesca", "cocina" },
            /* want_trade */ { "comerciar", "intercambiar", "intercambio" },
            /* where_from */ { "de dónde eres", "de donde eres", "de dónde vienes" },
            /* name */       { "cómo te llamas", "como te llamas", "tu nombre", "quién eres" },
            /* where_you */  { "dónde estás", "donde estas", "dónde andas", "por dónde andas" },
            /* level */      { "nivel", "niv" },
            /* cls */        { "qué clase", "que clase", "a qué juegas", "tu clase", "tu especialización" },
            /* how */        { "qué onda", "quiubo", "cómo andas", "qué tal", "que tal", "cómo estás", "como estas", "cómo va", "cómo te va", "todo bien" },
            /* doing */      { "qué haces", "que haces", "qué estás haciendo", "ocupado" },
            /* group */      { "grupo", "mazmorra", "banda", "invita", "inv", "mazmo" },
            /* group_ask */  { "quieres", "vienes", "te apuntas", "necesitas", "hacemos", "unirte", "vamos" },
            /* like */       { "te gusta", "te está chido", "te divierte" },
            /* help */       { "ayúdame", "ayudame", "puedes ayudarme", "necesito ayuda", "socorro" },
            /* compliment */ { "chido", "chingón", "neta eres bueno", "crack", "máquina", "genial", "el mejor", "eres un crack", "fenómeno" },
            /* greet */      { "qué onda", "quiubo", "qué hubo", "hola", "buenas", "buenos días", "buenas tardes", "buenas noches", "holi", "qué pasa" },
            /* question */   { "por qué", "porque", "cómo", "dónde", "quién", "cuándo", "qué", "eres", "tienes", "puedes" },
        },
    };
    return d;
}

} // namespace Playerbot::V2::ConvData
