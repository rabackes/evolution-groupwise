# Evolution loads its modules from here, also below EDS_EXTRA_PREFIXES
pkg_get_variable(EVOLUTION_MODULEDIR evolution-shell-3.0 moduledir)
pkg_get_variable(EVOLUTION_PREFIX evolution-shell-3.0 prefix)
file(RELATIVE_PATH _evolution_moduledir_rel "${EVOLUTION_PREFIX}" "${EVOLUTION_MODULEDIR}")
set(GW_EVOLUTION_MODULEDIR "${CMAKE_INSTALL_PREFIX}/${_evolution_moduledir_rel}")

add_library(module-groupwise-configuration MODULE module-groupwise-configuration.c e-groupwise-source-config.c e-groupwise-credentials-prompter-impl-aa.c)
set_target_properties(module-groupwise-configuration PROPERTIES PREFIX "")

# The mail view actions use the EUIManager of Evolution 3.56 (before: GtkUIManager)
if(EVOLUTION_SHELL_VERSION VERSION_GREATER_EQUAL 3.55.1)
	target_sources(module-groupwise-configuration PRIVATE e-groupwise-mail-ui.c e-groupwise-settings-window.c
		e-groupwise-access-tab.c e-groupwise-calendar-events.c e-groupwise-defaults.c e-groupwise-delete-dialog.c e-groupwise-events-tab.c e-groupwise-filr.c e-groupwise-filr-tab.c e-groupwise-junk-tab.c e-groupwise-mailbox-tab.c e-groupwise-name-selector.c e-groupwise-new-item.c e-groupwise-offline-prep.c e-groupwise-phone-message.c e-groupwise-events-port.c e-groupwise-proxy-calendar.c e-groupwise-proxy-options.c e-groupwise-proxy-tab.c e-groupwise-reply-fixup.c e-groupwise-rule-editor.c e-groupwise-rule-runner.c e-groupwise-rules-tab.c e-groupwise-send-options.c e-groupwise-sent-items.c e-groupwise-invitation.c e-groupwise-share-accept.c e-groupwise-share-tab.c e-groupwise-signature-sync.c e-groupwise-signatures-tab.c e-groupwise-travel-page.c e-groupwise-vacation-tab.c e-groupwise-ui-utils.c)
	target_compile_definitions(module-groupwise-configuration PRIVATE GW_HAVE_MAIL_UI)
	# e_mail_label_list_store_get_color() gives a GdkRGBA since 3.57.1
	if(EVOLUTION_SHELL_VERSION VERSION_GREATER_EQUAL 3.57.1)
		target_compile_definitions(module-groupwise-configuration PRIVATE GW_LABEL_COLOR_RGBA)
	endif()
else()
	message(STATUS "Evolution ${EVOLUTION_SHELL_VERSION}: no GroupWise actions in the mail view (need 3.56)")
endif()
target_link_libraries(module-groupwise-configuration PRIVATE egroupwise-eds PkgConfig::EVOLUTION_MAIL PkgConfig::EVOLUTION_SHELL PkgConfig::EVOLUTION_CALENDAR PkgConfig::EBOOK PkgConfig::EDATASERVERUI PkgConfig::WEBKIT2GTK)

install(TARGETS module-groupwise-configuration LIBRARY DESTINATION "${GW_EVOLUTION_MODULEDIR}")
