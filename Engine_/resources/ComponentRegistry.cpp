#include "resources/ComponentRegistry.h"

#include <stdexcept>

std::atomic_bool ComponentRegistry::s_sealed{false};

std::vector<ComponentRegistry::Binding>& ComponentRegistry::bindings() {
    static std::vector<Binding> s_bindings;
    return s_bindings;
}

void ComponentRegistry::addRaw(std::string name, ParseFn parse) {
    if (!parse)
        throw std::runtime_error("ComponentRegistry: Binding '" + name + "' ohne Parser.");
    if (s_sealed.load(std::memory_order_acquire))
        throw std::runtime_error(
            "ComponentRegistry: Binding '" + name + "' wurde nach dem ersten Ladevorgang "
            "registriert. Alle Bindings muessen beim Weltaufbau angemeldet werden "
            "(ComponentBindings::registerAll), sonst lesen die Lade-Worker eine Liste, "
            "die sich noch aendert.");
    bindings().push_back(Binding{std::move(name), std::move(parse)});
}

EntityResources ComponentRegistry::parse(const StyleMap& map) {
    // Ab jetzt lesen Worker-Threads die Binding-Liste — sie darf nicht mehr wachsen.
    s_sealed.store(true, std::memory_order_release);

    const StyleValueReader reader{map};
    const BindingContext   ctx{map, reader};

    EntityResources result;
    result.components.reserve(bindings().size());
    for (const Binding& binding : bindings())
        binding.parse(ctx, result);
    return result;
}

void ComponentRegistry::reset() {
    bindings().clear();
    s_sealed.store(false, std::memory_order_release);
}

std::size_t ComponentRegistry::size() {
    return bindings().size();
}
