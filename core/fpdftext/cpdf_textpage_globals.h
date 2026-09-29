// Copyright 2026 The PDFium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// SETERE extension.
//
// Глобальный рантайм-флаг извлечения текста: сохранять ли одиночные
// пробельные текстовые объекты. У пробела пустой bbox, и обычно PDFium
// отбрасывает такой объект по kSizeEpsilon, из-за чего явный пробел
// теряется и соседние слова слипаются ("информацияо"). Флаг по умолчанию
// выключен (прежнее поведение) и включается вызывающим кодом через
// FPDF_SetKeepSpaceTextObjects().

#ifndef CORE_FPDFTEXT_CPDF_TEXTPAGE_GLOBALS_H_
#define CORE_FPDFTEXT_CPDF_TEXTPAGE_GLOBALS_H_

namespace pdfium {

bool KeepSpaceTextObjects();
void SetKeepSpaceTextObjects(bool keep);

}  // namespace pdfium

#endif  // CORE_FPDFTEXT_CPDF_TEXTPAGE_GLOBALS_H_
