/*
 * Copyright (c) 2005-2018, BearWare.dk
 * 
 * Contact Information:
 *
 * Bjoern D. Rasmussen
 * Kirketoften 5
 * DK-8260 Viby J
 * Denmark
 * Email: contact@bearware.dk
 * Phone: +45 20 20 54 59
 * Web: http://www.bearware.dk
 *
 * This source code is part of the TeamTalk SDK owned by
 * BearWare.dk. Use of this file, or its compiled unit, requires a
 * TeamTalk SDK License Key issued by BearWare.dk.
 *
 * The TeamTalk SDK License Agreement along with its Terms and
 * Conditions are outlined in the file License.txt included with the
 * TeamTalk SDK distribution.
 *
 */

#include "MyQueue.h"

#include <cassert>
#include <cstdint>

MsgBlock::MsgBlock(std::size_t capacity) : m_buf(capacity) { }

MsgBlock::MsgBlock(const void* src, std::size_t len) : m_buf(len)
{
    Copy(src, len);
}

char* MsgBlock::Data()
{
    return m_buf.data();
}

const char* MsgBlock::Data() const
{
    return m_buf.data();
}

char* MsgBlock::RdPtr()
{
    return m_buf.data() + m_rd;
}

void MsgBlock::RdPtr(std::size_t offset)
{
    m_rd = offset <= m_wr - m_rd ? m_rd + offset : m_wr;
    assert(m_rd <= m_buf.size());
    assert(static_cast<std::int64_t> (m_rd) >= 0);
}

char* MsgBlock::WrPtr()
{
    assert(m_wr < m_buf.size());
    return m_buf.data() + m_wr;
}

void MsgBlock::WrPtr(std::size_t offset)
{
    assert(m_wr + offset <= m_buf.size());
    m_wr = offset <= m_buf.size() - m_wr ? m_wr + offset : m_buf.size();
    assert(static_cast<std::int64_t>(m_wr) >= 0);
}

std::size_t MsgBlock::Capacity() const
{
    return m_buf.size();
}

std::size_t MsgBlock::Length() const
{
    return m_wr - m_rd;
}

void MsgBlock::Length(std::size_t len)
{
    m_wr = m_rd + len <= m_buf.size() ? m_rd + len : m_buf.size();
    assert(static_cast<std::int64_t>(m_wr) >= 0);
}

int MsgBlock::Copy(const void* src, std::size_t len)
{
    if (len > m_buf.size() - m_wr)
        return -1;
    std::memcpy(m_buf.data() + m_wr, src, len);
    m_wr += len;
    assert(static_cast<std::int64_t>(m_wr) >= 0);
    return 0;
}
