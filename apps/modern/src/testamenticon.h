#pragma once
#include <QIcon>
#include <QPixmap>

inline QIcon testamentIcon()
{
    static const char *const pixels[]={
        "18 18 7 1",
        ". c None",
        "n c #1a1715",
        "g c #a06a30",
        "d c #4d3032",
        "b c #633d29",
        "k c #f9ca68",
        "l c #ead6a0",
        "..................",
        "..................",
        "....nnnnnnnnn.....",
        "...nggggggggnn....",
        "...ngddddddggnn...",
        "...ngdkddddggbn...",
        "...ngkkkdddggbn...",
        "...ngdkddddggbn...",
        "...ngdkddddggbn...",
        "...ngddddddggbn...",
        "...ngddggddggbn...",
        "...ngggggggggbn...",
        "...nllldllllgbn...",
        "...nllllllllgbn...",
        "....nnnnnnnnnn....",
        "..................",
        "..................",
        "..................",
    };
    const QPixmap artwork(pixels);
    QIcon icon;
    for (int scale : {1,2,3,4})
        icon.addPixmap(artwork.scaled(18*scale,18*scale,Qt::KeepAspectRatio,Qt::FastTransformation));
    return icon;
}
