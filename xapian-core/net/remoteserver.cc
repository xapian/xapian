/** @file
 *  @brief Xapian remote backend server base class
 */
/* Copyright (C) 2006-2026 Olly Betts
 * Copyright (C) 2006,2007,2009,2010 Lemur Consulting Ltd
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see
 * <https://www.gnu.org/licenses/>.
 */

#include <config.h>
#include "remoteserver.h"

#include "xapian/constants.h"
#include "xapian/database.h"
#include "xapian/enquire.h"
#include "xapian/error.h"
#include "xapian/matchspy.h"
#include "xapian/query.h"
#include "xapian/rset.h"
#include "xapian/valueiterator.h"

#include <signal.h>
#include <cerrno>
#include <cstdlib>
#include <memory>

#include "api/msetinternal.h"
#include "api/termlist.h"
#include "matcher/matcher.h"
#include "omassert.h"
#include "pack.h"
#include "realtime.h"
#include "serialise.h"
#include "serialise-double.h"
#include "serialise-error.h"
#include "str.h"
#include "stringutils.h"
#include "weight/weightinternal.h"

using namespace std;

[[noreturn]]
static void
throw_read_only()
{
    throw Xapian::InvalidOperationError("Server is read-only");
}

/// Class to throw when we receive the connection closing message.
struct ConnectionClosed { };

RemoteServer::RemoteServer(const vector<string>& dbpaths,
                           int fdin_, int fdout_,
                           double active_timeout_, double idle_timeout_,
                           bool writable_)
    : RemoteConnection(fdin_, fdout_, string()),
      writable(writable_),
      active_timeout(active_timeout_), idle_timeout(idle_timeout_)
{
    // Catch errors opening the database and propagate them to the client.
    try {
        Assert(!dbpaths.empty());
        // We always open the database read-only to start with.  If we're
        // writable, the client can ask to be upgraded to write access once
        // connected if it wants it.
        db = new Xapian::Database(dbpaths[0]);
        // Build a better description than Database::get_description() gives
        // in the variable context.  FIXME: improve Database::get_description()
        // and then just use that instead.
        context = dbpaths[0];

        vector<string>::const_iterator i(dbpaths.begin());
        for (++i; i != dbpaths.end(); ++i) {
            db->add_database(Xapian::Database(*i));
            context += ' ';
            context += *i;
        }
    } catch (const Xapian::Error &err) {
        // Propagate the exception to the client.
        send_message(REPLY_EXCEPTION, serialise_error(err));
        // And rethrow it so our caller can log it and close the connection.
        throw;
    }

#ifndef __WIN32__
    // It's simplest to just ignore SIGPIPE.  We'll still know if the
    // connection dies because we'll get EPIPE back from write().
    //
    // This is OK because RemoteServer subclasses are only used in
    // specialised programs - if we expose any of them as API classes
    // then we should use SO_NOSIGPIPE/MSG_NOSIGNAL instead like we do
    // on the client side.
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR)
        throw Xapian::NetworkError("Couldn't set SIGPIPE to SIG_IGN", errno);
#endif

    // Send greeting message.
    msg_update(string_view());
}

RemoteServer::~RemoteServer()
{
    delete db;
    // wdb is either NULL or equal to db, so we shouldn't delete it too!
}

message_type
RemoteServer::get_message(double timeout, string & result,
                          message_type required_type)
{
    double end_time = RealTime::end_time(timeout);
    int type = RemoteConnection::get_message(result, end_time);

    // Handle "shutdown connection" message here.  Treat EOF here for a read-only
    // database the same way since a read-only client just closes the
    // connection when done.
    if (type == MSG_SHUTDOWN || (type < 0 && wdb == nullptr))
        throw ConnectionClosed();
    if (type < 0)
        throw Xapian::NetworkError("Connection closed unexpectedly");
    if (type >= MSG_MAX) {
        string errmsg("Invalid message type ");
        errmsg += str(type);
        throw Xapian::NetworkError(errmsg);
    }
    if (required_type != MSG_MAX && type != int(required_type)) {
        string errmsg("Expecting message type ");
        errmsg += str(int(required_type));
        errmsg += ", got ";
        errmsg += str(type);
        throw Xapian::NetworkError(errmsg);
    }
    return static_cast<message_type>(type);
}

void
RemoteServer::send_message(reply_type type, string_view message)
{
    double end_time = RealTime::end_time(active_timeout);
    unsigned char type_as_char = static_cast<unsigned char>(type);
    RemoteConnection::send_message(type_as_char, message, end_time);
}

typedef void (RemoteServer::* dispatch_func)(string_view);

void
RemoteServer::run()
{
    while (true) {
        try {
            string message;
            size_t type = get_message(idle_timeout, message);
            switch (type) {
                case MSG_ALLTERMS:
                    msg_allterms(message);
                    continue;
                case MSG_COLLFREQ:
                    msg_collfreq(message);
                    continue;
                case MSG_DOCUMENT:
                    msg_document(message);
                    continue;
                case MSG_TERMEXISTS:
                    msg_termexists(message);
                    continue;
                case MSG_TERMFREQ:
                    msg_termfreq(message);
                    continue;
                case MSG_VALUESTATS:
                    msg_valuestats(message);
                    continue;
                case MSG_KEEPALIVE:
                    msg_keepalive(message);
                    continue;
                case MSG_DOCLENGTH:
                    msg_doclength(message);
                    continue;
                case MSG_QUERY:
                    msg_query(message);
                    continue;
                case MSG_TERMLIST:
                    msg_termlist(message);
                    continue;
                case MSG_POSITIONLIST:
                    msg_positionlist(message);
                    continue;
                case MSG_POSTLIST:
                    msg_postlist(message);
                    continue;
                case MSG_REOPEN:
                    msg_reopen(message);
                    continue;
                case MSG_UPDATE:
                    msg_update(message);
                    continue;
                case MSG_ADDDOCUMENT:
                    msg_adddocument(message);
                    continue;
                case MSG_CANCEL:
                    msg_cancel(message);
                    continue;
                case MSG_DELETEDOCUMENTTERM:
                    msg_deletedocumentterm(message);
                    continue;
                case MSG_COMMIT:
                    msg_commit(message);
                    continue;
                case MSG_REPLACEDOCUMENT:
                    msg_replacedocument(message);
                    continue;
                case MSG_REPLACEDOCUMENTTERM:
                    msg_replacedocumentterm(message);
                    continue;
                case MSG_DELETEDOCUMENT:
                    msg_deletedocument(message);
                    continue;
                case MSG_WRITEACCESS:
                    msg_writeaccess(message);
                    continue;
                case MSG_GETMETADATA:
                    msg_getmetadata(message);
                    continue;
                case MSG_SETMETADATA:
                    msg_setmetadata(message);
                    continue;
                case MSG_REQUESTDOCUMENT:
                    msg_requestdocument(message);
                    continue;
                case MSG_ADDSPELLING:
                    msg_addspelling(message);
                    continue;
                case MSG_REMOVESPELLING:
                    msg_removespelling(message);
                    continue;
                case MSG_METADATAKEYLIST:
                    msg_metadatakeylist(message);
                    continue;
                case MSG_FREQS:
                    msg_freqs(message);
                    continue;
                case MSG_UNIQUETERMS:
                    msg_uniqueterms(message);
                    continue;
                case MSG_WDFDOCMAX:
                    msg_wdfdocmax(message);
                    continue;
                case MSG_POSITIONLISTCOUNT:
                    msg_positionlistcount(message);
                    continue;
                case MSG_RECONSTRUCTTEXT:
                    msg_reconstructtext(message);
                    continue;
                case MSG_SYNONYMTERMLIST:
                    msg_synonymtermlist(message);
                    continue;
                case MSG_SYNONYMKEYLIST:
                    msg_synonymkeylist(message);
                    continue;
                case MSG_ADDSYNONYM:
                    msg_addsynonym(message);
                    continue;
                case MSG_REMOVESYNONYM:
                    msg_removesynonym(message);
                    continue;
                case MSG_CLEARSYNONYMS:
                    msg_clearsynonyms(message);
                    continue;
                default: {
                    // MSG_GETMSET - used during a conversation.
                    // MSG_SHUTDOWN - handled by get_message().
                    string errmsg("Unexpected message type ");
                    errmsg += str(type);
                    throw Xapian::InvalidArgumentError(errmsg);
                }
            }
        } catch (const Xapian::NetworkTimeoutError & e) {
            try {
                // We've had a timeout, so the client may not be listening, so
                // set the end_time to 1 and if we can't send the message right
                // away, just exit and the client will cope.
                send_message(REPLY_EXCEPTION, serialise_error(e), 1.0);
            } catch (...) {
            }
            // And rethrow it so our caller can log it and close the
            // connection.
            throw;
        } catch (const Xapian::NetworkError &) {
            // All other network errors mean we are fatally confused and are
            // unlikely to be able to communicate further across this
            // connection.  So we don't try to propagate the error to the
            // client, but instead just rethrow the exception so our caller can
            // log it and close the connection.
            throw;
        } catch (const Xapian::Error &e) {
            // Propagate the exception to the client, then return to the main
            // message handling loop.
            send_message(REPLY_EXCEPTION, serialise_error(e));
        } catch (ConnectionClosed &) {
            return;
        } catch (...) {
            // Propagate an unknown exception to the client.
            send_message(REPLY_EXCEPTION, {});
            // And rethrow it so our caller can log it and close the
            // connection.
            throw;
        }
    }
}

void
RemoteServer::msg_allterms(string_view prefix)
{
    string reply;
    string prev(prefix);
    for (Xapian::TermIterator t = db->allterms_begin(prefix);
         t != db->allterms_end(prefix);
         ++t) {
        const string& term = *t;
        size_t reuse = common_prefix_length(prev, term, 255);
        reply.append(1, char(reuse));
        pack_uint(reply, term.size() - reuse);
        reply.append(term, reuse, string::npos);
        pack_uint(reply, t.get_termfreq());
        prev = term;
    }
    send_message(REPLY_ALLTERMS, reply);
}

void
RemoteServer::msg_termlist(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_TERMLIST");
    }
    Xapian::TermIterator t = db->termlist_begin(did);
    Xapian::termcount num_terms = 0;
    if (t.internal)
        num_terms = t.internal->get_approx_size();
    string reply;
    pack_uint(reply, db->get_doclength(did));
    pack_uint_last(reply, num_terms);
    send_message(REPLY_TERMLISTHEADER, reply);

    reply.resize(0);
    string prev;
    while (t != db->termlist_end(did)) {
        const string& term = *t;
        size_t reuse = common_prefix_length(prev, term, 255);
        reply.append(1, char(reuse));
        pack_uint(reply, term.size() - reuse);
        reply.append(term, reuse, string::npos);
        pack_uint(reply, t.get_wdf());
        pack_uint(reply, t.get_termfreq());
        prev = term;
        ++t;
    }
    send_message(REPLY_TERMLIST, reply);
}

void
RemoteServer::msg_positionlist(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_POSITIONLIST");
    }
    string term(p, p_end - p);

    string reply;
    Xapian::termpos lastpos = static_cast<Xapian::termpos>(-1);
    for (Xapian::PositionIterator i = db->positionlist_begin(did, term);
         i != db->positionlist_end(did, term);
         ++i) {
        Xapian::termpos pos = *i;
        pack_uint(reply, UNSIGNED_OVERFLOW_OK(pos - lastpos - 1));
        lastpos = pos;
    }
    send_message(REPLY_POSITIONLIST, reply);
}

void
RemoteServer::msg_positionlistcount(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_POSITIONLISTCOUNT");
    }

    // This is kind of clumsy, but what the public API requires.
    Xapian::termcount result = 0;
    Xapian::TermIterator termit = db->termlist_begin(did);
    if (termit != db->termlist_end(did)) {
        string term(p, p_end - p);
        termit.skip_to(term);
        if (termit != db->termlist_end(did) && *termit == term) {
            result = termit.positionlist_count();
        }
    }
    string reply;
    pack_uint_last(reply, result);
    send_message(REPLY_POSITIONLISTCOUNT, reply);
}

void
RemoteServer::msg_postlist(string_view term)
{
    Xapian::doccount termfreq = db->get_termfreq(term);
    string reply;
    pack_uint_last(reply, termfreq);
    send_message(REPLY_POSTLISTHEADER, reply);

    reply.resize(0);
    Xapian::docid lastdocid = 0;
    for (Xapian::PostingIterator i = db->postlist_begin(term);
         i != db->postlist_end(term);
         ++i) {
        Xapian::docid newdocid = *i;
        pack_uint(reply, newdocid - lastdocid - 1);
        pack_uint(reply, i.get_wdf());

        lastdocid = newdocid;
    }

    send_message(REPLY_POSTLIST, reply);
}

void
RemoteServer::msg_writeaccess(string_view msg)
{
    if (!writable)
        throw_read_only();

    int flags = 0;
    const char *p = msg.data();
    const char *p_end = p + msg.size();
    if (p != p_end) {
        unsigned flag_bits;
        if (!unpack_uint_last(&p, p_end, &flag_bits)) {
            throw Xapian::NetworkError("Bad flags in MSG_WRITEACCESS");
        }
        flags = flag_bits &~ Xapian::DB_ACTION_MASK_;
    }

    wdb = new Xapian::WritableDatabase(db->lock(flags));
    delete db;
    db = wdb;
    msg_update(msg);
}

void
RemoteServer::msg_reopen(string_view msg)
{
    if (!db->reopen()) {
        send_message(REPLY_DONE, {});
        return;
    }
    msg_update(msg);
}

void
RemoteServer::msg_update(string_view)
{
    static const char protocol[2] = {
        char(XAPIAN_REMOTE_PROTOCOL_MAJOR_VERSION),
        char(XAPIAN_REMOTE_PROTOCOL_MINOR_VERSION)
    };
    string message(protocol, 2);
    Xapian::doccount num_docs = db->get_doccount();
    pack_uint(message, num_docs);
    pack_uint(message, db->get_lastdocid() - num_docs);
    Xapian::termcount doclen_lb = db->get_doclength_lower_bound();
    pack_uint(message, doclen_lb);
    pack_uint(message, db->get_doclength_upper_bound() - doclen_lb);
    pack_bool(message, db->has_positions());
    pack_uint(message, db->get_total_length());
    message += db->get_uuid();
    send_message(REPLY_UPDATE, message);
}

void
RemoteServer::msg_query(string_view message_in)
{
    const char *p = message_in.data();
    const char *p_end = p + message_in.size();

    // Unserialise the Query.
    string_view serialised_query;
    if (!unpack_string_view(&p, p_end, serialised_query)) {
        throw Xapian::NetworkError("Bad MSG_QUERY");
    }

    Xapian::Query query(Xapian::Query::unserialise(serialised_query, reg));

    // Unserialise assorted Enquire settings.
    Xapian::termcount qlen;
    Xapian::valueno collapse_max;
    if (!unpack_uint(&p, p_end, &qlen) ||
        !unpack_uint(&p, p_end, &collapse_max)) {
        throw Xapian::NetworkError("Bad MSG_QUERY");
    }

    Xapian::valueno collapse_key = Xapian::BAD_VALUENO;
    if (collapse_max) {
        if (!unpack_uint(&p, p_end, &collapse_key)) {
            throw Xapian::NetworkError("Bad MSG_QUERY");
        }
    }

    if (p_end - p < 4 || static_cast<unsigned char>(*p) > 2) {
        throw Xapian::NetworkError("bad message (docid_order)");
    }
    Xapian::Enquire::docid_order order;
    order = static_cast<Xapian::Enquire::docid_order>(*p++);

    if (static_cast<unsigned char>(*p) > 3) {
        throw Xapian::NetworkError("bad message (sort_by)");
    }
    Xapian::Enquire::Internal::sort_setting sort_by;
    sort_by = static_cast<Xapian::Enquire::Internal::sort_setting>(*p++);

    Xapian::valueno sort_key = Xapian::BAD_VALUENO;
    if (sort_by != Xapian::Enquire::Internal::REL) {
        if (!unpack_uint(&p, p_end, &sort_key)) {
            throw Xapian::NetworkError("Bad MSG_QUERY");
        }
    }

    bool sort_value_forward;
    if (!unpack_bool(&p, p_end, &sort_value_forward)) {
        throw Xapian::NetworkError("bad message (sort_value_forward)");
    }

    double time_limit = unserialise_double(&p, p_end);

    int percent_threshold = *p++;
    if (percent_threshold < 0 || percent_threshold > 100) {
        throw Xapian::NetworkError("bad message (percent_threshold)");
    }

    double weight_threshold = unserialise_double(&p, p_end);
    if (weight_threshold < 0) {
        throw Xapian::NetworkError("bad message (weight_threshold)");
    }

    // Unserialise the Weight object.
    string_view wtname;
    if (!unpack_string_view(&p, p_end, wtname)) {
        throw Xapian::NetworkError("Bad MSG_QUERY");
    }

    const Xapian::Weight * wttype = reg.get_weighting_scheme(wtname);
    if (wttype == nullptr) {
        // Note: user weighting schemes should be registered by adding them to
        // a Registry, and setting the context using
        // RemoteServer::set_registry().
        string m = "Weighting scheme ";
        m += wtname;
        m += " not registered";
        throw Xapian::InvalidArgumentError(m);
    }

    string serialised_weight;
    if (!unpack_string(&p, p_end, serialised_weight)) {
        throw Xapian::NetworkError("Bad MSG_QUERY");
    }
    unique_ptr<Xapian::Weight> wt(wttype->unserialise(serialised_weight));

    // Unserialise the RSet object.
    string_view serialised_rset;
    if (!unpack_string_view(&p, p_end, serialised_rset)) {
        throw Xapian::NetworkError("Bad MSG_QUERY");
    }
    Xapian::RSet rset = unserialise_rset(serialised_rset);

    // Unserialise any MatchSpy objects.
    string serialised_spy;
    vector<Xapian::Internal::opt_intrusive_ptr<Xapian::MatchSpy>> matchspies;
    while (p != p_end) {
        string_view spytype;
        if (!unpack_string_view(&p, p_end, spytype)) {
            throw Xapian::NetworkError("Bad MSG_QUERY");
        }
        const Xapian::MatchSpy * spyclass = reg.get_match_spy(spytype);
        if (spyclass == nullptr) {
            string m = "Match spy ";
            m += spytype;
            m += " not registered";
            throw Xapian::InvalidArgumentError(m);
        }

        if (!unpack_string(&p, p_end, serialised_spy)) {
            throw Xapian::NetworkError("Bad MSG_QUERY");
        }
        matchspies.push_back(spyclass->unserialise(serialised_spy,
                                                   reg)->release());
    }

    Xapian::Weight::Internal local_stats;
    Matcher matcher(*db,
                    query, qlen, &rset, local_stats, *wt,
                    false,
                    collapse_key, collapse_max,
                    percent_threshold, weight_threshold,
                    order, sort_key, sort_by, sort_value_forward, time_limit,
                    matchspies);

    send_message(REPLY_STATS, serialise_stats(local_stats));

    string message;
    get_message(active_timeout, message, MSG_GETMSET);
    p = message.c_str();
    p_end = p + message.size();

    Xapian::termcount first;
    Xapian::termcount maxitems;
    Xapian::termcount check_at_least;
    string_view sorter_type;
    if (!unpack_uint(&p, p_end, &first) ||
        !unpack_uint(&p, p_end, &maxitems) ||
        !unpack_uint(&p, p_end, &check_at_least) ||
        !unpack_string_view(&p, p_end, sorter_type)) {
        throw Xapian::NetworkError("Bad MSG_GETMSET");
    }
    unique_ptr<Xapian::KeyMaker> sorter;
    if (!sorter_type.empty()) {
        const Xapian::KeyMaker* sorterclass = reg.get_key_maker(sorter_type);
        if (sorterclass == nullptr) {
            string m = "KeyMaker ";
            m += sorter_type;
            m += " not registered";
            throw Xapian::InvalidArgumentError(m);
        }

        string serialised_sorter;
        if (!unpack_string(&p, p_end, serialised_sorter)) {
            throw Xapian::NetworkError("Bad MSG_GETMSET");
        }
        sorter.reset(sorterclass->unserialise(serialised_sorter, reg));
    }

    unique_ptr<Xapian::Weight::Internal> total_stats(new Xapian::Weight::Internal);
    unserialise_stats(p, p_end, *total_stats);

    Xapian::MSet mset = matcher.get_mset(first, maxitems, check_at_least,
                                         *total_stats, *wt, nullptr,
                                         sorter.get(),
                                         collapse_key, collapse_max,
                                         percent_threshold, weight_threshold,
                                         order,
                                         sort_key, sort_by, sort_value_forward,
                                         time_limit, matchspies);
    // FIXME: The local side already has these stats, except for the maxpart
    // information.
    mset.internal->set_stats(total_stats.release());

    message.resize(0);
    for (auto i : matchspies) {
        pack_string(message, i->serialise_results());
    }
    message += mset.internal->serialise();
    send_message(REPLY_RESULTS, message);
}

void
RemoteServer::msg_document(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_DOCUMENT");
    }

    Xapian::Document doc = db->get_document(did);

    send_message(REPLY_DOCDATA, doc.get_data());

    Xapian::ValueIterator i;
    for (i = doc.values_begin(); i != doc.values_end(); ++i) {
        string item;
        pack_uint(item, i.get_valueno());
        item += *i;
        send_message(REPLY_VALUE, item);
    }
    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_keepalive(string_view)
{
    // Ensure *our* database stays alive, as it may contain remote databases!
    db->keep_alive();
    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_termexists(string_view term)
{
    send_message((db->term_exists(term) ? REPLY_TERMEXISTS
                                        : REPLY_TERMDOESNTEXIST), {});
}

void
RemoteServer::msg_collfreq(string_view term)
{
    string reply;
    pack_uint_last(reply, db->get_collection_freq(term));
    send_message(REPLY_COLLFREQ, reply);
}

void
RemoteServer::msg_termfreq(string_view term)
{
    string reply;
    pack_uint_last(reply, db->get_termfreq(term));
    send_message(REPLY_TERMFREQ, reply);
}

void
RemoteServer::msg_freqs(string_view term)
{
    string msg;
    pack_uint(msg, db->get_termfreq(term));
    pack_uint_last(msg, db->get_collection_freq(term));
    send_message(REPLY_FREQS, msg);
}

void
RemoteServer::msg_valuestats(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::valueno slot;
    if (!unpack_uint_last(&p, p_end, &slot)) {
        throw Xapian::NetworkError("Bad MSG_VALUESTATS");
    }
    string message_out;
    pack_uint(message_out, db->get_value_freq(slot));
    pack_string(message_out, db->get_value_lower_bound(slot));
    message_out += db->get_value_upper_bound(slot);

    send_message(REPLY_VALUESTATS, message_out);
}

void
RemoteServer::msg_doclength(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_DOCLENGTH");
    }
    string reply;
    pack_uint_last(reply, db->get_doclength(did));
    send_message(REPLY_DOCLENGTH, reply);
}

void
RemoteServer::msg_uniqueterms(string_view message)
{
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_UNIQUETERMS");
    }
    string reply;
    pack_uint_last(reply, db->get_unique_terms(did));
    send_message(REPLY_UNIQUETERMS, reply);
}

void
RemoteServer::msg_wdfdocmax(string_view message)
{
    const char* p = message.data();
    const char* p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_WDFDOCMAX");
    }
    string reply;
    pack_uint_last(reply, db->get_wdfdocmax(did));
    send_message(REPLY_WDFDOCMAX, reply);
}

void
RemoteServer::msg_reconstructtext(string_view message)
{
    const char* p = message.data();
    const char* p_end = p + message.size();
    Xapian::docid did;
    size_t length;
    Xapian::termpos start_pos, end_pos;
    if (!unpack_uint(&p, p_end, &did) ||
        !unpack_uint(&p, p_end, &length) ||
        !unpack_uint(&p, p_end, &start_pos) ||
        !unpack_uint(&p, p_end, &end_pos)) {
        throw Xapian::NetworkError("Bad MSG_RECONSTRUCTTEXT");
    }
    send_message(REPLY_RECONSTRUCTTEXT,
                 db->reconstruct_text(did, length, {p, size_t(p_end - p)},
                                      start_pos, end_pos));
}

void
RemoteServer::msg_commit(string_view)
{
    if (!wdb)
        throw_read_only();

    wdb->commit();

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_cancel(string_view)
{
    if (!wdb)
        throw_read_only();

    // We can't call cancel since that's an internal method, but this
    // has the same effect with minimal additional overhead.
    wdb->begin_transaction(false);
    wdb->cancel_transaction();

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_adddocument(string_view message)
{
    if (!wdb)
        throw_read_only();

    Xapian::docid did = wdb->add_document(unserialise_document(message));

    string reply;
    pack_uint_last(reply, did);
    send_message(REPLY_ADDDOCUMENT, reply);
}

void
RemoteServer::msg_deletedocument(string_view message)
{
    if (!wdb)
        throw_read_only();

    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_DELETEDOCUMENT");
    }

    wdb->delete_document(did);

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_deletedocumentterm(string_view message)
{
    if (!wdb)
        throw_read_only();

    wdb->delete_document(message);

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_replacedocument(string_view message)
{
    if (!wdb)
        throw_read_only();

    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_REPLACEDOCUMENT");
    }

    string_view s(p, p_end - p);
    wdb->replace_document(did, unserialise_document(s));

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_replacedocumentterm(string_view message)
{
    if (!wdb)
        throw_read_only();

    const char *p = message.data();
    const char *p_end = p + message.size();
    string_view unique_term;
    if (!unpack_string_view(&p, p_end, unique_term)) {
        throw Xapian::NetworkError("Bad MSG_REPLACEDOCUMENTTERM");
    }
    string_view s(p, p_end - p);
    auto did = wdb->replace_document(unique_term, unserialise_document(s));
    string reply;
    pack_uint_last(reply, did);
    send_message(REPLY_ADDDOCUMENT, reply);
}

void
RemoteServer::msg_getmetadata(string_view message)
{
    send_message(REPLY_METADATA, db->get_metadata(message));
}

void
RemoteServer::msg_metadatakeylist(string_view prefix)
{
    string reply;
    string prev(prefix);
    for (Xapian::TermIterator t = db->metadata_keys_begin(prefix);
         t != db->metadata_keys_end(prefix);
         ++t) {
        const string& term = *t;
        size_t reuse = common_prefix_length(prev, term, 255);
        reply.append(1, char(reuse));
        pack_uint(reply, term.size() - reuse);
        reply.append(term, reuse, string::npos);
        prev = term;
    }
    send_message(REPLY_METADATAKEYLIST, reply);
}

void
RemoteServer::msg_setmetadata(string_view message)
{
    if (!wdb)
        throw_read_only();
    const char *p = message.data();
    const char *p_end = p + message.size();
    string_view key;
    if (!unpack_string_view(&p, p_end, key)) {
        throw Xapian::NetworkError("Bad MSG_SETMETADATA");
    }
    string val(p, p_end - p);
    wdb->set_metadata(key, val);

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_requestdocument(string_view message)
{
    const char* p = message.data();
    const char* p_end = p + message.size();
    Xapian::docid did;
    if (!unpack_uint_last(&p, p_end, &did)) {
        throw Xapian::NetworkError("Bad MSG_REQUESTDOCUMENT");
    }
    db->internal->request_document(did);

    send_message(REPLY_DONE, string_view());
}

void
RemoteServer::msg_addspelling(string_view message)
{
    if (!wdb)
        throw_read_only();
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::termcount freqinc;
    if (!unpack_uint(&p, p_end, &freqinc)) {
        throw Xapian::NetworkError("Bad MSG_ADDSPELLING");
    }
    wdb->add_spelling(string_view(p, p_end - p), freqinc);

    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_removespelling(string_view message)
{
    if (!wdb)
        throw_read_only();
    const char *p = message.data();
    const char *p_end = p + message.size();
    Xapian::termcount freqdec;
    if (!unpack_uint(&p, p_end, &freqdec)) {
        throw Xapian::NetworkError("Bad MSG_REMOVESPELLING");
    }
    auto result = wdb->remove_spelling(string_view(p, p_end - p), freqdec);
    string reply;
    pack_uint_last(reply, result);
    send_message(REPLY_REMOVESPELLING, reply);
}

void
RemoteServer::msg_synonymtermlist(string_view message)
{
    Xapian::TermIterator t = db->synonyms_begin(message);
    string reply, prev;
    while (t != db->synonyms_end(message)) {
        const string& term = *t;
        size_t reuse = common_prefix_length(prev, term, 255);
        reply.append(1, char(reuse));
        pack_uint(reply, term.size() - reuse);
        reply.append(term, reuse, string::npos);
        prev = term;
        ++t;
    }
    send_message(REPLY_SYNONYMTERMLIST, reply);
}

void
RemoteServer::msg_synonymkeylist(string_view message)
{
    Xapian::TermIterator t = db->synonym_keys_begin(message);
    string reply, prev;
    while (t != db->synonym_keys_end(message)) {
        const string& term = *t;
        size_t reuse = common_prefix_length(prev, term, 255);
        reply.append(1, char(reuse));
        pack_uint(reply, term.size() - reuse);
        reply.append(term, reuse, string::npos);
        prev = term;
        ++t;
    }
    send_message(REPLY_SYNONYMKEYLIST, reply);
}

void
RemoteServer::msg_addsynonym(string_view message)
{
    if (!wdb)
        throw_read_only();
    const char* p = message.data();
    const char* p_end = p + message.size();
    // Get the term
    string_view term;
    if (!unpack_string_view(&p, p_end, term)) {
        throw Xapian::NetworkError("Bad MSG_ADDSYNONYM");
    }
    wdb->add_synonym(term, string_view(p, p_end - p));
    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_removesynonym(string_view message)
{
    if (!wdb)
        throw_read_only();
    const char* p = message.data();
    const char* p_end = p + message.size();
    // Get the term
    string_view term;
    if (!unpack_string_view(&p, p_end, term)) {
        throw Xapian::NetworkError("Bad MSG_REMOVESYNONYM");
    }
    wdb->remove_synonym(term, string_view(p, p_end - p));
    send_message(REPLY_DONE, {});
}

void
RemoteServer::msg_clearsynonyms(string_view message)
{
    if (!wdb)
        throw_read_only();
    wdb->clear_synonyms(message);
    send_message(REPLY_DONE, {});
}
