#ifndef AI_FACTORY_H
#define AI_FACTORY_H

#include "ai_provider.h"
#include "gemini_provider.h"
#include "openai_provider.h"
#include "local_provider.h"

// =====================================================================
//  FACTORY PROVIDER AI: Istanzia il servizio scelto in settings.txt
//  Supporta: "gemini", "openai", "local" (server locale su PC con Qwen2.5-VL)
// =====================================================================

inline IAIProvider* createAIProvider(const String& providerName) {
    String name = providerName;
    name.toLowerCase();
    name.trim();

    if (name == "local") {
        return new LocalProvider();
    }
    if (name == "openai") {
        return new OpenAIProvider();
    }

    // Predefinito: Google Gemini
    return new GeminiProvider();
}

#endif
