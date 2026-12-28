#pragma once
#include "resourcecatalog.h"
class ModuleStore;

bool isReviewedGlossary(const CatalogResource &resource);
bool isReviewedGlossaryDigest(const QString &digest);
QString reviewedGlossaryDigest();
QByteArray convertReviewedGlossary(const QByteArray &source,QString &error);
bool installReviewedGlossary(ModuleStore &store,const QString &path,QString &error);
