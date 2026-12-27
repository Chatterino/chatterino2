// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/splits/SplitContainer.hpp"

namespace chatterino {

struct SplitContainerNode final
    : public std::enable_shared_from_this<SplitContainerNode> {
    SplitContainerNode();
    SplitContainerNode(Split *_split, SplitContainerNode *_parent);

    /**
     * @exposeenum c2.SplitContainerNodeType
     */
    enum class Type {
        EmptyRoot,
        Split,
        VerticalContainer,
        HorizontalContainer,
    };

    Type getType() const;
    Split *getSplit() const;
    SplitContainerNode *getParent() const;
    qreal getHorizontalFlex() const;
    qreal getVerticalFlex() const;
    const std::vector<std::shared_ptr<SplitContainerNode>> &getChildren();

private:
    bool isOrContainsNode(SplitContainerNode *_node);
    SplitContainerNode *findNodeContainingSplit(Split *_split);
    void insertSplitRelative(Split *_split, SplitDirection _direction);
    void nestSplitIntoCollection(Split *_split, SplitDirection _direction);
    void insertNextToThis(Split *_split, SplitDirection _direction);
    void setSplit(Split *_split);
    SplitContainer::Position releaseSplit();
    qreal getFlex(bool isVertical);
    qreal getSize(bool isVertical);
    qreal getChildrensTotalFlex(bool isVertical);
    void layout(bool addSpacing, float _scale,
                std::vector<SplitContainer::DropRect> &dropRects_,
                std::vector<SplitContainer::ResizeRect> &resizeRects);

    // Clamps the flex values ensuring they're never below 0
    void clamp();

    static Type toContainerType(SplitDirection _dir);

    Type type_;
    Split *split_;
    SplitContainerNode *preferedFocusTarget_{};
    SplitContainerNode *parent_;
    QRectF geometry_;
    qreal flexH_ = 1;
    qreal flexV_ = 1;
    std::vector<std::shared_ptr<SplitContainerNode>> children_;

    friend class SplitContainer;
};

}  // namespace chatterino
