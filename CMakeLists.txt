cmake_minimum_required(VERSION 3.20)
project(Testament VERSION 1.0.0 LANGUAGES CXX)
set(TESTAMENT_RELEASE_VERSION "1.0.0-beta.6")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(DEFINED ENV{TESTAMENT_EXTRA_INCLUDE} AND NOT "$ENV{TESTAMENT_EXTRA_INCLUDE}" STREQUAL "")
    include_directories(SYSTEM "$ENV{TESTAMENT_EXTRA_INCLUDE}")
    set(CMAKE_REQUIRED_INCLUDES "$ENV{TESTAMENT_EXTRA_INCLUDE}")
    add_compile_options("-ffile-prefix-map=$ENV{TESTAMENT_EXTRA_INCLUDE}=boost-headers")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Sql Network Concurrent)
find_package(Qt6 COMPONENTS Pdf QUIET)
find_package(Qt6 COMPONENTS PdfWidgets QUIET)
find_package(Qt6 COMPONENTS Network QUIET)
find_package(LibArchive REQUIRED)
find_package(Iconv REQUIRED)

add_library(testament-core STATIC
    core/scripture/scriptureengine.cpp
    core/scripture/search.cpp
    core/personal/personalstore.cpp
    core/personal/userbackup.cpp
    core/library/modulestore.cpp
    core/library/resourcecatalog.cpp
    core/library/reviewedresource.cpp
    core/library/scriptureinstall.cpp
    core/research/connectionstore.cpp
    core/research/researchnavigation.cpp
    core/research/versification.cpp
    core/research/referenceworks.cpp
    core/research/hebrewtext.cpp
    core/research/localmedia.cpp
    core/research/localplayer.cpp
    core/research/mediaplayer.cpp
    core/research/mediaprobe.cpp
    core/research/sourcedconnections.cpp
    core/research/lexicon.cpp
    core/research/scriptureexcerpts.cpp
    core/buddy/studybuddy.cpp
    core/atlas/atlasdatabase.cpp
    core/atlas/gazetteer.cpp
)
target_link_libraries(testament-core PUBLIC Qt6::Core Qt6::Sql PRIVATE LibArchive::LibArchive)
target_include_directories(testament-core PUBLIC
    core/scripture core/personal core/library core/research core/buddy core/atlas)

find_package(PkgConfig REQUIRED)
option(TESTAMENT_EXPERIMENTAL_SWORD "Enable private experimental SWORD integration" OFF)
if (TESTAMENT_EXPERIMENTAL_SWORD)
    find_package(Qt6 REQUIRED COMPONENTS Concurrent)
    pkg_check_modules(SWORD REQUIRED IMPORTED_TARGET sword>=1.9)
    add_library(testament-sword STATIC core/library/swordadapter.cpp)
    target_include_directories(testament-sword PUBLIC core/library)
    target_link_libraries(testament-sword PRIVATE Qt6::Core PkgConfig::SWORD)
endif()

pkg_check_modules(LIBSSH REQUIRED IMPORTED_TARGET libssh>=0.10)
pkg_check_modules(LIBCURL REQUIRED IMPORTED_TARGET libcurl>=7.85)
pkg_check_modules(LIBVLC QUIET IMPORTED_TARGET libvlc>=3.0)
if (LIBVLC_FOUND)
    target_link_libraries(testament-core PRIVATE PkgConfig::LIBVLC)
    target_compile_definitions(testament-core PRIVATE TESTAMENT_LIBVLC)
endif()

add_library(testament-communications STATIC core/communications/ircclient.cpp core/communications/networkdirectory.cpp
    core/communications/telnetclient.cpp core/communications/terminal.cpp core/communications/modemtransfer.cpp core/communications/feedreader.cpp core/communications/nntpclient.cpp core/communications/newsattachment.cpp core/communications/mimetext.cpp core/communications/nzbimport.cpp core/communications/sshclient.cpp)
target_link_libraries(testament-communications PUBLIC Qt6::Core Qt6::Network PkgConfig::LIBSSH PRIVATE Iconv::Iconv)
target_include_directories(testament-communications PUBLIC core/communications)
find_package(QXmppQt6 CONFIG QUIET)
if (QXmppQt6_FOUND)
    add_library(testament-xmpp STATIC core/communications/xmppsession.cpp core/communications/pinnedhttps.cpp)
    target_compile_features(testament-xmpp PRIVATE cxx_std_20)
    target_link_libraries(testament-xmpp PRIVATE QXmpp::QXmpp Qt6::Network Qt6::Concurrent PkgConfig::LIBCURL)
    target_link_libraries(testament-communications PRIVATE testament-xmpp)
    target_compile_definitions(testament-communications PUBLIC TESTAMENT_XMPP)
endif()


add_library(testament-transfers STATIC core/transfers/transferqueue.cpp core/transfers/dccoffer.cpp core/transfers/sftpclient.cpp core/transfers/ftptransfer.cpp core/transfers/newssegments.cpp core/transfers/recoveryjob.cpp)
target_include_directories(testament-transfers PUBLIC core/transfers)
target_link_libraries(testament-transfers PUBLIC Qt6::Core Qt6::Network testament-communications PkgConfig::LIBCURL)
pkg_check_modules(LIBTORRENT QUIET IMPORTED_TARGET libtorrent-rasterbar>=2.0)
include(CheckIncludeFileCXX)
check_include_file_cxx("boost/config.hpp" TESTAMENT_BOOST_HEADERS)
if (LIBTORRENT_FOUND AND TESTAMENT_BOOST_HEADERS)
    target_sources(testament-transfers PRIVATE core/transfers/torrentjob.cpp)
    target_link_libraries(testament-transfers PRIVATE PkgConfig::LIBTORRENT)
    target_compile_definitions(testament-transfers PUBLIC TESTAMENT_TORRENT)
elseif (LIBTORRENT_FOUND)
    message(STATUS "libtorrent found but Boost headers are missing; torrent support disabled")
endif()


add_library(testament-widgets OBJECT
    apps/modern/src/savedpanels.cpp
    apps/modern/src/downloadsworkspace.cpp
    apps/modern/src/recoveryworkspace.cpp
    apps/modern/src/sftpbrowser.cpp
    apps/modern/src/xdccdirectory.cpp
    apps/modern/src/mainwindow.cpp
    apps/modern/src/applicationtheme.cpp
    apps/modern/src/localai.cpp
    apps/modern/src/cathedralchrome.cpp
    apps/modern/src/courtyardscene.cpp
    apps/modern/src/courtyardcompanions.cpp
    apps/modern/src/wordsofjesus.cpp
    apps/modern/src/endpointdirectory.cpp
    apps/modern/src/communitydirectory.cpp
    apps/modern/src/feedworkspace.cpp
    apps/modern/src/newsworkspace.cpp
    apps/modern/src/newscache.cpp
    apps/modern/src/fellowshipworkspace.cpp
    apps/modern/src/irchistory.cpp
    apps/modern/src/bbsworkspace.cpp
    apps/modern/src/searchworkspace.cpp
    apps/modern/src/studyworkspace.cpp
    apps/modern/src/libraryworkspace.cpp
    core/library/localdocument.cpp
    apps/modern/src/cathedralskin.cpp
    apps/modern/src/catalogbrowser.cpp
    apps/modern/src/scripturepresentation.cpp
    apps/modern/src/parallelworkspace.cpp
    apps/modern/src/connectionsworkspace.cpp
    apps/modern/src/sourcedconnectionsworkspace.cpp
    apps/modern/src/atlasworkspace.cpp
    apps/modern/src/atlasgeometry.cpp
    apps/modern/src/lexiconworkspace.cpp
    apps/modern/src/mailworkspace.cpp
    apps/modern/src/mailtransport.cpp
    apps/modern/src/imapmailbox.cpp
    apps/modern/src/mailaccounts.cpp
    apps/modern/src/mailkeyring.cpp
    apps/modern/src/mailoauth.cpp
    apps/modern/src/mailmime.cpp
    apps/modern/src/pop3receive.cpp
    apps/modern/src/reviewedcollections.cpp
    apps/modern/src/nativecatalogue.cpp
    apps/modern/src/referenceworkspace.cpp
    apps/modern/src/hebrewworkspace.cpp
    apps/modern/src/galleryworkspace.cpp
    apps/modern/src/mediaworkspace.cpp
    apps/modern/src/scriptureexcerptsworkspace.cpp
    themes/cathedral/cathedral.qrc
    themes/cathedral/connected.qrc
    themes/modern/testament-modern.qrc
    themes/modern/modern-style.qrc
    themes/illuminated/cathedral.qrc
    themes/library/library.qrc
    themes/modern/welcome.qrc
    themes/modern/buddy.qrc
    themes/modern/wordsofjesus.qrc
)
target_link_libraries(testament-widgets PUBLIC testament-core testament-communications testament-transfers Qt6::Widgets Qt6::Concurrent Qt6::Network PRIVATE PkgConfig::LIBCURL)
if(Qt6Pdf_FOUND)
    target_link_libraries(testament-widgets PRIVATE Qt6::Pdf)
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_PDF)
endif()
if(Qt6PdfWidgets_FOUND)
    target_link_libraries(testament-widgets PRIVATE Qt6::PdfWidgets)
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_PDF_WIDGETS)
endif()
pkg_check_modules(LIBSODIUM QUIET IMPORTED_TARGET libsodium)
if(LIBSODIUM_FOUND)
    target_link_libraries(testament-widgets PRIVATE PkgConfig::LIBSODIUM)
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_NATIVE_SIGNATURES)
endif()
# Optional production trust anchor: the operator's 64-character Ed25519 public key (never the private key).
# Empty keeps the per-profile trust prompt used by review builds.
set(TESTAMENT_CATALOGUE_PUBLIC_KEY "" CACHE STRING "Embedded Ed25519 public key for signed native catalogues")
if(TESTAMENT_CATALOGUE_PUBLIC_KEY)
    if(NOT TESTAMENT_CATALOGUE_PUBLIC_KEY MATCHES "^[0-9a-f]+$")
        message(FATAL_ERROR "TESTAMENT_CATALOGUE_PUBLIC_KEY must be 64 lowercase hexadecimal characters")
    endif()
    string(LENGTH "${TESTAMENT_CATALOGUE_PUBLIC_KEY}" catalogue_key_length)
    if(NOT catalogue_key_length EQUAL 64)
        message(FATAL_ERROR "TESTAMENT_CATALOGUE_PUBLIC_KEY must be 64 lowercase hexadecimal characters")
    endif()
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_CATALOGUE_PUBLIC_KEY="${TESTAMENT_CATALOGUE_PUBLIC_KEY}")
endif()
pkg_check_modules(LIBSECRET QUIET IMPORTED_TARGET libsecret-1)
if(LIBSECRET_FOUND)
    target_link_libraries(testament-widgets PRIVATE PkgConfig::LIBSECRET)
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_SECRET_SERVICE)
endif()
target_include_directories(testament-widgets PUBLIC apps/modern/src)
target_compile_definitions(testament-widgets PRIVATE TESTAMENT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(testament-widgets PRIVATE TESTAMENT_RELEASE_VERSION="${TESTAMENT_RELEASE_VERSION}")
if (QXmppQt6_FOUND)
    target_sources(testament-widgets PRIVATE apps/modern/src/xmppworkspace.cpp)
endif()
if (LIBTORRENT_FOUND)
    target_sources(testament-widgets PRIVATE apps/modern/src/torrentworkspace.cpp)
endif()




if (TESTAMENT_EXPERIMENTAL_SWORD)
    target_sources(testament-widgets PRIVATE apps/modern/src/swordworkspace.cpp)
    target_link_libraries(testament-widgets PRIVATE testament-sword Qt6::Concurrent)
    target_compile_definitions(testament-widgets PRIVATE TESTAMENT_SWORD)
endif()

option(TESTAMENT_BROWSER "Build the optional Qt WebEngine browser" ON)
if(TESTAMENT_BROWSER)
    find_package(Qt6WebEngineWidgets CONFIG QUIET)
    if(TARGET Qt6::WebEngineWidgets)
        target_sources(testament-widgets PRIVATE apps/modern/src/browserworkspace.cpp apps/modern/src/browserdownloads.cpp)
        target_link_libraries(testament-widgets PUBLIC Qt6::WebEngineWidgets)
        target_compile_definitions(testament-widgets PUBLIC TESTAMENT_WEBENGINE)
    endif()
endif()

add_executable(testament apps/modern/src/main.cpp)
target_link_libraries(testament PRIVATE testament-widgets)
target_compile_definitions(testament PRIVATE TESTAMENT_RELEASE_VERSION="${TESTAMENT_RELEASE_VERSION}")
# Explicit review payload. Additional translations and datasets require a
# separate redistribution decision before joining this allowlist.
install(TARGETS testament RUNTIME DESTINATION bin)
install(PROGRAMS packaging/testament-check-dependencies DESTINATION bin)
install(FILES packaging/release-layout DESTINATION share/testament)
install(FILES packaging/org.irongatelabs.Testament.desktop DESTINATION share/applications)
install(FILES data/scripture/scripture.sqlite DESTINATION share/testament/data/scripture)
install(FILES resources/directory/christian.json DESTINATION share/testament/resources/directory)
install(FILES resources/catalog/research.json DESTINATION share/testament/resources/catalog)
install(FILES resources/catalog/discover/living.json DESTINATION share/testament/resources/catalog/discover)
install(FILES resources/research/natural-earth-coastline.json resources/research/scripture-excerpts-06i.json
    DESTINATION share/testament/resources/research)
install(FILES resources/research/versification/joel-v1.json DESTINATION share/testament/resources/research/versification)


include(CTest)
if(BUILD_TESTING)
    add_executable(documents-tests tests/documents.cpp core/library/localdocument.cpp)
    target_include_directories(documents-tests PRIVATE core/library)
    target_link_libraries(documents-tests PRIVATE Qt6::Widgets LibArchive::LibArchive)
    if(Qt6Pdf_FOUND)
        target_link_libraries(documents-tests PRIVATE Qt6::Pdf)
        target_compile_definitions(documents-tests PRIVATE TESTAMENT_PDF)
    endif()
    add_test(NAME documents COMMAND documents-tests)
    set_tests_properties(documents PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    foreach(suite IN ITEMS scripture personal modules connections buddy atlas lexicon excerpts)
        add_executable(${suite}-tests tests/${suite}.cpp)
        target_link_libraries(${suite}-tests PRIVATE testament-core)
    endforeach()
    add_test(NAME scripture COMMAND scripture-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-web-asv.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-web-asv-ylt.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-web-asv-ylt-darby.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-web-asv-ylt-darby-webster.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-sprint05.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-sprint05-oshb.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-sprint05-segond.sqlite")
    foreach(suite IN ITEMS personal modules buddy)
        add_test(NAME ${suite} COMMAND ${suite}-tests)
    endforeach()
    add_test(NAME excerpts COMMAND excerpts-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/research/scripture-excerpts.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/research/scripture-excerpts-06b.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/research/scripture-excerpts-06i.json")
    add_test(NAME lexicon COMMAND lexicon-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/strongs-lexicon.sqlite")
    add_test(NAME atlas COMMAND atlas-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/openbible-atlas.sqlite")
    add_test(NAME connections COMMAND connections-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/openbible-connections.sqlite")
    add_executable(references-tests tests/references.cpp)
    target_link_libraries(references-tests PRIVATE testament-core)
    # Public source archives omit held review data (Easton, Henry Concise): the suite then uses the
    # approved Henry database for commentary checks and a synthetic dictionary fixture.
    set(reference_full "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/ccel-reference-full.sqlite")
    if(NOT EXISTS "${reference_full}")
        set(reference_full "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/ccel-reference.sqlite")
    endif()
    add_test(NAME references COMMAND references-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/ccel-reference.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/sources/oshb/Ruth.xml"
        "${reference_full}"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/datasets/ccel-reference-06b.sqlite")
    add_executable(choir-tests tests/choir.cpp)
    target_link_libraries(choir-tests PRIVATE testament-core testament-transfers)
    add_test(NAME choir COMMAND choir-tests)
    set_tests_properties(choir PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
    add_executable(choircatalog-tests tests/choircatalog.cpp)
    target_link_libraries(choircatalog-tests PRIVATE testament-widgets)
    add_test(NAME choircatalog COMMAND choircatalog-tests)
    set_tests_properties(choircatalog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 25)
    add_executable(media-tests tests/media.cpp)
    target_link_libraries(media-tests PRIVATE testament-core)
    add_test(NAME media COMMAND media-tests)
    set_tests_properties(media PROPERTIES TIMEOUT 15)
    add_executable(navigation-tests tests/navigation.cpp)
    target_link_libraries(navigation-tests PRIVATE testament-core)
    add_test(NAME navigation COMMAND navigation-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/research/versification/joel-v1.json")
    if(UNIX)
        add_executable(ssh-tests tests/ssh.cpp)
        target_link_libraries(ssh-tests PRIVATE testament-communications testament-transfers)
        target_compile_definitions(ssh-tests PRIVATE WITH_SERVER)
        add_test(NAME ssh COMMAND ssh-tests)
        set_tests_properties(ssh PROPERTIES TIMEOUT 22)
    endif()
    add_executable(bbs-tests tests/bbs.cpp)
    target_link_libraries(bbs-tests PRIVATE testament-communications)
    add_test(NAME bbs COMMAND bbs-tests)
    set_tests_properties(bbs PROPERTIES TIMEOUT 20)
    add_executable(irc-tests tests/irc.cpp)
    target_link_libraries(irc-tests PRIVATE testament-widgets)
    add_test(NAME irc COMMAND irc-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-cert.pem" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-key.pem" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-cert.pem" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-key.pem")
    set_tests_properties(irc PROPERTIES TIMEOUT 20)
    add_executable(ircreliability-tests tests/ircreliability.cpp)
    target_link_libraries(ircreliability-tests PRIVATE testament-widgets)
    add_test(NAME ircreliability COMMAND ircreliability-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-cert.pem" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-key.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-mismatch-test-cert.pem" "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-mismatch-test-key.pem")
    set_tests_properties(ircreliability PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    add_executable(feeds-tests tests/feeds.cpp)
    target_link_libraries(feeds-tests PRIVATE testament-widgets)
    add_test(NAME feeds COMMAND feeds-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite")
    set_tests_properties(feeds PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(nntp-tests tests/nntp.cpp)
    target_link_libraries(nntp-tests PRIVATE testament-widgets)
    add_test(NAME nntp COMMAND nntp-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-cert.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-key.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-cert.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-key.pem")
    set_tests_properties(nntp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
    add_executable(transfer-tests tests/transfers.cpp)
    target_link_libraries(transfer-tests PRIVATE testament-transfers testament-core)
    add_test(NAME transfers COMMAND transfer-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-cert.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-test-key.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-cert.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-key.pem")
    set_tests_properties(transfers PROPERTIES TIMEOUT 30)
    add_executable(newsstream-tests tests/newsstream.cpp)
    target_link_libraries(newsstream-tests PRIVATE testament-transfers)
    add_test(NAME newsstream COMMAND newsstream-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-cert.pem"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/irc-trusted-test-key.pem")
    set_tests_properties(newsstream PROPERTIES TIMEOUT 45)
    add_executable(livinglibrary-tests tests/livinglibrary.cpp)
    target_link_libraries(livinglibrary-tests PRIVATE testament-widgets)
    add_test(NAME livinglibrary COMMAND livinglibrary-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/catalog/discover/living.json"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/sources/reviewed/engwebp-glo01-20261124.htm"
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite")
    set_tests_properties(livinglibrary PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 35)
    add_executable(scriptureinstall-tests tests/scriptureinstall.cpp)
    target_link_libraries(scriptureinstall-tests PRIVATE testament-core testament-transfers)
    add_test(NAME scriptureinstall COMMAND scriptureinstall-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-sprint05-segond.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/sources/rv1909/spaRV1909_vpl.zip")
    add_executable(communitydirectory-tests tests/communitydirectory.cpp)
    target_link_libraries(communitydirectory-tests PRIVATE testament-widgets)
    add_test(NAME communitydirectory COMMAND communitydirectory-tests)
    set_tests_properties(communitydirectory PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)
    add_executable(scripturelifecycle-tests tests/scripturelifecycle.cpp)
    target_link_libraries(scripturelifecycle-tests PRIVATE testament-widgets)
    add_test(NAME scripturelifecycle COMMAND scripturelifecycle-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture-sprint05-segond.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/sources/rv1909/spaRV1909_vpl.zip")
    set_tests_properties(scripturelifecycle PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_executable(workspace-tests tests/workspaces.cpp)
    target_link_libraries(workspace-tests PRIVATE testament-widgets)
    target_compile_definitions(workspace-tests PRIVATE TESTAMENT_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME workspaces COMMAND workspace-tests
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/sources/reviewed/engwebp-glo01-20261124.htm")
    add_test(NAME appearance-welcome COMMAND workspace-tests --appearance-welcome
        "${CMAKE_CURRENT_SOURCE_DIR}/data/scripture/scripture.sqlite")
    add_test(NAME cathedral COMMAND workspace-tests --cathedral)
    add_test(NAME library-flagship COMMAND workspace-tests --library-flagship)
    set_tests_properties(workspaces appearance-welcome cathedral library-flagship PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

if(BUILD_TESTING)
    add_executable(sprint06k-engine-tests tests/sprint06kengines.cpp)
    target_link_libraries(sprint06k-engine-tests PRIVATE testament-core testament-transfers)
    if(TESTAMENT_EXPERIMENTAL_SWORD)
        target_link_libraries(sprint06k-engine-tests PRIVATE testament-sword)
        target_compile_definitions(sprint06k-engine-tests PRIVATE TESTAMENT_SWORD_PROBE)
    endif()
endif()
if(BUILD_TESTING AND LIBTORRENT_FOUND)
    add_executable(sprint06k-torrent-tests tests/sprint06ktorrent.cpp)
    target_link_libraries(sprint06k-torrent-tests PRIVATE testament-transfers PkgConfig::LIBTORRENT)
endif()
if(BUILD_TESTING AND QXmppQt6_FOUND)
    add_executable(sprint06k-xmpp-tests tests/sprint06kxmpp.cpp
        apps/modern/src/xmppworkspace.cpp apps/modern/src/savedpanels.cpp)
    target_include_directories(sprint06k-xmpp-tests PRIVATE apps/modern/src)
    target_compile_features(sprint06k-xmpp-tests PRIVATE cxx_std_20)
    target_link_libraries(sprint06k-xmpp-tests PRIVATE testament-communications testament-xmpp QXmpp::QXmpp Qt6::Widgets Qt6::Concurrent)
endif()

if(BUILD_TESTING AND TESTAMENT_BROWSER AND TARGET Qt6::WebEngineWidgets)
    add_executable(sprint06l-browser-tests tests/browserintegration.cpp)
    target_link_libraries(sprint06l-browser-tests PRIVATE testament-widgets)
endif()

if(BUILD_TESTING)
    add_executable(sprint10-tests tests/sprint10.cpp)
    target_link_libraries(sprint10-tests PRIVATE testament-widgets)
endif()

install(FILES themes/modern/fonts/OFL-1.1.txt themes/modern/words-of-jesus-provenance.md
              resources/sources/web/engwebp_about.htm DESTINATION share/testament/notices)
install(FILES packaging/content-inventory.tsv DESTINATION share/testament/notices)
install(FILES packaging/notices/THIRD-PARTY-SOFTWARE.md packaging/notices/CONTENT-NOTICES.md packaging/notices/ARTWORK-NOTICE.md packaging/notices/ARTWORK-PROVENANCE.md COPYING LICENSE.md DESTINATION share/testament/notices)
