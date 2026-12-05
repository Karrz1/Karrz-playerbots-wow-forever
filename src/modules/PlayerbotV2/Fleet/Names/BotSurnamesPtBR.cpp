// Brazilian Portuguese bot surnames (ptBR): boteco and padaria food, family-name puns (Silvassauro, Dossantos), Brazilian
// memes and slang, folklore and a few heroic ones. One word each, like the core's own surnames. Not consumed: bots may share one.

#include "../BotLocaleNames.h"

namespace Playerbot::V2::Fleet::LocaleNames {

std::vector<Name> const& BrazilianSurnames()
{
    static std::vector<Name> const names = {
        // ---- boteco and padaria -------------------------------------------------------------------------------------
        { "Coxinha", kAny }, { "Brigadeiro", kAny }, { "Pãodequeijo", kAny }, { "Feijoada", kAny }, { "Pastel", kAny },
        { "Farofa", kAny }, { "Açaí", kAny }, { "Caipirinha", kAny }, { "Guaraná", kAny }, { "Mortadela", kAny },
        { "Tapioca", kAny }, { "Moqueca", kAny }, { "Churrasco", kAny }, { "Picanha", kAny }, { "Paçoca", kAny },
        { "Quindim", kAny }, { "Esfiha", kAny }, { "Cuscuz", kAny }, { "Pamonha", kAny }, { "Torresmo", kAny },
        // ---- family puns joined into one word -----------------------------------------------------------------------
        { "Silvassauro", kAny }, { "Dossantos", kAny }, { "Dafarofa", kAny }, { "Churrasqueiro", kAny }, { "Esquineiro", kAny },
        { "Botequeiro", kAny }, { "Padeiro", kAny }, { "Pagodeiro", kAny }, { "Lajeiro", kAny }, { "Dosanjos", kAny },
        // ---- memes and slang ----------------------------------------------------------------------------------------
        { "Sextou", kAny }, { "Malandro", kAny }, { "Gambiarra", kAny }, { "Jeitinho", kAny }, { "Zoeiro", kAny },
        { "Brabo", kAny }, { "Firmeza", kAny }, { "Mitou", kAny }, { "Tranquilão", kAny }, { "Preguiçoso", kAny },
        { "Fofoqueiro", kAny }, { "Pãoduro", kAny }, { "Cabeçadura", kAny }, { "Boapraça", kAny }, { "Gentefina", kAny },
        { "Treteiro", kAny }, { "Resenha", kAny }, { "Rolezeiro", kAny }, { "Marrento", kAny }, { "Fominha", kAny },
        // ---- gamer slang --------------------------------------------------------------------------------------------
        { "Noobão", kAny }, { "Lagado", kAny }, { "Lootador", kAny }, { "Puxador", kAny }, { "Wipador", kAny },
        { "Tanqueiro", kAny }, { "Curandeiro", kAny }, { "Afkeiro", kAny }, { "Carregado", kAny }, { "Tryhard", kAny },
        // ---- folklore and heroic ------------------------------------------------------------------------------------
        { "Saci", kAny }, { "Curupira", kAny }, { "Boitatá", kAny }, { "Iara", kAny }, { "Mapinguari", kAny },
        { "Mulasemcabeça", kAny }, { "Botorosa", kAny }, { "Lobisomem", kAny }, { "Cuca", kAny }, { "Caipora", kAny },
        { "Coraçãodeferro", kAny }, { "Quebraaço", kAny }, { "Luadeprata", kAny }, { "Sombranegra", kAny }, { "Ventania", kAny },
    };
    return names;
}

} // namespace Playerbot::V2::Fleet::LocaleNames
