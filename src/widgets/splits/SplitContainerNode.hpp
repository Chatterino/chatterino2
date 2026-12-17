// SPDX-FileCopyrightText: 2026 Contributors to Chatterino <https://chatterino.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include "widgets/splits/SplitContainer.hpp"

namespace chatterino {

struct SplitContainer::Node final : public std::enable_shared_from_this<Node> {
    Node();
    Node(Split *_split, Node *_parent);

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
    Node *getParent() const;
    qreal getHorizontalFlex() const;
    qreal getVerticalFlex() const;
    const std::vector<std::shared_ptr<Node>> &getChildren();

private:
    bool isOrContainsNode(Node *_node);
    Node *findNodeContainingSplit(Split *_split);
    void insertSplitRelative(Split *_split, SplitDirection _direction);
    void nestSplitIntoCollection(Split *_split, SplitDirection _direction);
    void insertNextToThis(Split *_split, SplitDirection _direction);
    void setSplit(Split *_split);
    Position releaseSplit();
    qreal getFlex(bool isVertical);
    qreal getSize(bool isVertical);
    qreal getChildrensTotalFlex(bool isVertical);
    void layout(bool addSpacing, float _scale,
                std::vector<DropRect> &dropRects_,
                std::vector<ResizeRect> &resizeRects);

    // Clamps the flex values ensuring they're never below 0
    void clamp();

    static Type toContainerType(SplitDirection _dir);

    Type type_;
    Split *split_;
    Node *preferedFocusTarget_{};
    Node *parent_;
    QRectF geometry_;
    qreal flexH_ = 1;
    qreal flexV_ = 1;
    std::vector<std::shared_ptr<Node>> children_;

    friend class SplitContainer;
};

} // namespace chatterino
