#pragma once

#include "library/libraryfeature.h"

class PlayerManager;

class DiscoverFeature final : public LibraryFeature {
  public:
    DiscoverFeature(Library* library, UserSettingsPointer config, PlayerManager* players);
    QVariant title() override;
    TreeItemModel* sidebarModel() const override;
    void bindLibraryWidget(WLibrary* widget, KeyboardEventFilter*) override;
    void activate() override;

  private:
    TreeItemModel* const m_tree;
    PlayerManager* const m_players;
};
