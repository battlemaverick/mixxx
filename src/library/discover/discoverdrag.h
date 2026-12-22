#pragma once

#include <QDropEvent>
#include <QMimeData>
#include <QPointer>
#include <functional>

namespace discover {

class DeckDrag final : public QMimeData {
  public:
    explicit DeckDrag(std::function<void(const QString&)> action)
            : drop(std::move(action)) {
        setData("application/x-mixxx-discover-track", "internal");
    }
    const std::function<void(const QString&)> drop;
};

class DragSource {
  public:
    virtual ~DragSource() = default;
    QPointer<DeckDrag> payload;
};

inline const DeckDrag* deckDrag(const QDropEvent* event) {
    if (const auto* drag = dynamic_cast<const DeckDrag*>(event->mimeData())) {
        return drag;
    }
    const auto* source = dynamic_cast<const DragSource*>(event->source());
    return source ? source->payload.data() : nullptr;
}

}
