#pragma once

#include <memory>

namespace cueba {

// Paramètres propres à un type de cue. Chaque type fournit sa classe dérivée.
class CueParams {
public:
    virtual ~CueParams() = default;
    virtual std::unique_ptr<CueParams> clone() const = 0;
    virtual bool equals(const CueParams& other) const = 0;
};

// Implémentation commune de clone() et equals() ; Derived doit définir operator==.
template <typename Derived>
class CueParamsBase : public CueParams {
public:
    std::unique_ptr<CueParams> clone() const override
    {
        return std::make_unique<Derived>(static_cast<const Derived&>(*this));
    }
    bool equals(const CueParams& other) const override
    {
        const auto* o = dynamic_cast<const Derived*>(&other);
        return o && static_cast<const Derived&>(*this) == *o;
    }
    // La base ne porte aucune donnée : permet aux classes dérivées d'utiliser « = default ».
    friend bool operator==(const CueParamsBase&, const CueParamsBase&) { return true; }
};

} // namespace cueba
